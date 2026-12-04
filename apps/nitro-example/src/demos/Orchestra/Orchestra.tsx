import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import type { FC } from 'react';
import {
  ScrollView,
  ScrollViewContent,
  Text,
  TextInput,
  useColorScheme,
  View,
} from 'nitro-ui-renderer';
import { Platform } from 'nitro-ui-core';
import { useRoute } from 'nitro-ui-navigation';
import { AudioContext } from 'nitro-audio-api';

import { Button, Card, Container, RoundButton } from '../../components';
import type { RootStackParamList } from '../../navigation/RootStack';
import { colors, layout, typography } from '../../styles';
import { activatePlaybackSession } from '../../utils/audio';
import { metroHost } from '../../utils/metroHost';
import AudioClockMap from './AudioClockMap';
import OrchestraClient from './OrchestraClient';
import type { OrchestraSnapshot } from './OrchestraClient';
import Scheduler, { mergeParts } from './Scheduler';
import Synth from './Synth';
import { NEUTRAL_CONSOLE } from './Console';
import type { ConsoleSettings } from './Console';
import ConsolePanel from './ConsolePanel';
import CountIn from './CountIn';
import DrumPads from './DrumPads';
import NoteRoll from './NoteRoll';
import type { NoteListener } from './Scheduler';
import type { Score, ScorePart } from './protocol';

const SERVER_PORT = 8765;
// Matches the dashboard's default, long enough to put the phones down.
const COUNT_IN_MS = 3000;

// The server usually runs on the laptop that serves the JS bundle, so its
// host would be the best default, but NitroUI does not tell (see `metroHost`).
// Inputs survive navigating away within a session.
let lastServerUrl = `ws://${metroHost() ?? '192.168.0.10'}:${SERVER_PORT}`;
let lastName = `${Platform.OS}-${Math.random().toString(36).slice(2, 6)}`;

interface Engine {
  context: AudioContext;
  clockMap: AudioClockMap;
  synth: Synth;
  scheduler: Scheduler;
  client: OrchestraClient;
}

const IDLE_SNAPSHOT: OrchestraSnapshot = {
  status: 'disconnected',
  playerId: null,
  state: null,
  me: null,
};

const Orchestra: FC = () => {
  const params = useRoute().params as RootStackParamList['Orchestra'];
  const scannedUrl = params?.url;
  const [serverUrl, setServerUrl] = useState(scannedUrl ?? lastServerUrl);
  const [name, setName] = useState(params?.name ?? lastName);
  // A NitroUI text input takes its text colour from the system appearance.
  const inputBackground =
    useColorScheme() === 'dark' ? colors.recess : colors.textPrimary;
  const [snapshot, setSnapshot] = useState<OrchestraSnapshot>(IDLE_SNAPSHOT);
  // Beat and note cues go straight to the roll, so they never
  // re-render the whole screen.
  const beatListeners = useRef(new Set<(beat: number) => void>());
  const noteListeners = useRef(new Set<NoteListener>());
  const [consoleSettings, setConsoleSettings] =
    useState<ConsoleSettings>(NEUTRAL_CONSOLE);

  const engine = useRef<Engine | null>(null);
  const nameRef = useRef(name);
  nameRef.current = name;

  useEffect(() => {
    lastServerUrl = serverUrl;
    lastName = name;
  }, [serverUrl, name]);

  const disconnect = useCallback(() => {
    const current = engine.current;
    engine.current = null;
    if (!current) {
      return;
    }
    current.client.disconnect();
    current.scheduler.stop();
    current.clockMap.stop();
    current.synth.dispose();
    current.context.close();
    setSnapshot(IDLE_SNAPSHOT);
  }, []);

  const connectTo = useCallback(
    async (url: string) => {
      disconnect();

      await activatePlaybackSession();

      // Small hardware buffers keep the gap between rendering a note and
      // hearing it short, and getOutputTimestamp() reports that gap exactly.
      const context = new AudioContext({ latencyHint: 'balanced' });
      if (context.state === 'suspended') {
        await context.resume();
      }

      const client = new OrchestraClient({
        url: url.trim(),
        name: nameRef.current.trim() || lastName,
        platform: Platform.OS,
        readLocal: () => ({
          outputLatencyMs: context.outputLatency * 1000,
          trimMs: 0,
        }),
        onChange: setSnapshot,
      });
      const clockMap = new AudioClockMap(context, 'outputTimestamp');
      // Recorded instruments come from the same server, over http.
      const synth = new Synth(
        context,
        url
          .trim()
          .replace(/^ws(s?):\/\//, 'http$1://')
          .replace(/\/+$/, '')
      );
      const scheduler = new Scheduler(
        context,
        client.clockSync,
        clockMap,
        synth
      );

      scheduler.onBeat((beat) => {
        beatListeners.current.forEach((listener) => listener(beat));
      });
      scheduler.onNote((cue) => {
        noteListeners.current.forEach((listener) => listener(cue));
      });

      engine.current = { context, clockMap, synth, scheduler, client };
      clockMap.start();
      scheduler.start();
      client.connect();
    },
    [disconnect]
  );

  const connect = useCallback(
    () => connectTo(serverUrl),
    [connectTo, serverUrl]
  );

  // A scanned QR code deep-links here with the server URL: connect without a
  // tap, and again whenever a new code is scanned.
  useEffect(() => {
    if (scannedUrl) {
      setServerUrl(scannedUrl);
      connectTo(scannedUrl);
    }
  }, [scannedUrl, connectTo]);

  useEffect(() => disconnect, [disconnect]);

  // Hand every state change (transport, parts, tempo) and the console's note
  // controls to the scheduler.
  useEffect(() => {
    const current = engine.current;
    const { state, me } = snapshot;
    if (!current || !state || !me) {
      return;
    }
    current.scheduler.configure({
      transport: state.transport,
      score: state.score,
      partIndices: me.partIndices,
      console: consoleSettings,
      muted: me.muted ?? false,
      trimMs: 0,
    });
  }, [snapshot, consoleSettings]);

  // Output controls act on the synth directly, so they are heard at once.
  const { cutoff, resonance } = consoleSettings;
  useEffect(() => {
    engine.current?.synth.setFilter(cutoff, resonance);
  }, [cutoff, resonance, snapshot.status]);

  const muted = snapshot.me?.muted ?? false;
  useEffect(() => {
    engine.current?.synth.setMuted(muted);
  }, [muted]);

  const transport = snapshot.state?.transport;
  const subscribeToBeats = useCallback((listener: (beat: number) => void) => {
    const listeners = beatListeners.current;
    listeners.add(listener);
    return () => {
      listeners.delete(listener);
    };
  }, []);
  const subscribeToNotes = useCallback((listener: NoteListener) => {
    const listeners = noteListeners.current;
    listeners.add(listener);
    return () => {
      listeners.delete(listener);
    };
  }, []);

  const playing = transport?.playing ?? false;
  const startBar = snapshot.state?.startBar ?? 1;
  const toggleTransport = useCallback(() => {
    const client = engine.current?.client;
    if (playing) {
      client?.stop();
    } else {
      client?.start(COUNT_IN_MS);
    }
  }, [playing]);

  const connected = snapshot.status !== 'disconnected';
  const parts =
    snapshot.state && snapshot.me
      ? myParts(snapshot.state.score, snapshot.me.partIndices)
      : [];
  const accent = parts[0]?.color ?? colors.blue;
  const score = snapshot.state?.score;
  const partIndicesKey = snapshot.me?.partIndices.join(',') ?? '';
  const myNotes = useMemo(
    () =>
      score && partIndicesKey
        ? mergeParts(score, partIndicesKey.split(',').map(Number))
        : [],
    [score, partIndicesKey]
  );
  if (connected) {
    return (
      <Container>
        <View layout={{ flex: 1, gap: 12 }}>
          <View
            layout={{ flexDirection: 'row', alignItems: 'center', gap: 12 }}
          >
            <View layout={{ flex: 1 }}>
              <Text {...typography.caption} numberOfLines={1}>
                {(score?.title ?? 'Connecting…').toUpperCase()}
              </Text>
              <View
                layout={{
                  flexDirection: 'row',
                  alignItems: 'center',
                  gap: layout.spacing,
                  marginVertical: 2,
                }}
              >
                <View
                  layout={{ width: 10, height: 10 }}
                  style={{ cornerRadius: 5, background: accent }}
                />
                <Text
                  color={colors.textPrimary}
                  fontSize={22}
                  fontWeight="bold"
                  numberOfLines={1}
                  layout={{ flexShrink: 1 }}
                >
                  {partsLabel(parts)}
                </Text>
              </View>
              <Text {...typography.hint} numberOfLines={1}>
                {transportLine(transport?.bpm, playing, startBar, muted)}
              </Text>
            </View>
            <RoundButton
              icon={playing ? 'stop' : 'play'}
              onPress={toggleTransport}
              disabled={!snapshot.state}
              size={56}
              color={accent}
            />
          </View>
          <View layout={{ flex: 1, overflow: 'hidden' }}>
            <NoteRoll
              notes={myNotes}
              parts={score?.parts ?? []}
              lengthBeats={score?.lengthBeats ?? 0}
              bpm={transport?.bpm ?? 120}
              playing={playing}
              epoch={transport?.epoch ?? 0}
              subscribeToBeats={subscribeToBeats}
              subscribeToNotes={subscribeToNotes}
            />
            {engine.current && (
              <CountIn
                transport={transport}
                clockSync={engine.current.client.clockSync}
                accent={accent}
              />
            )}
          </View>
          <DrumPads
            notes={myNotes}
            parts={score?.parts ?? []}
            subscribeToNotes={subscribeToNotes}
          />
          {/* Not in a ScrollView: dragging the XY pad would fight the scroll. */}
          <ConsolePanel
            settings={consoleSettings}
            onChange={setConsoleSettings}
            accent={accent}
          />
        </View>
      </Container>
    );
  }

  return (
    <Container>
      <ScrollView>
        <ScrollViewContent
          layout={{ gap: layout.spacing * 2, paddingBottom: 48 }}
        >
          <Card>
            <Text {...typography.sectionTitle}>Join the orchestra</Text>
            <Text {...typography.hint}>
              Scan the QR code on the orchestra dashboard, or enter the address
              it shows.
            </Text>
            <Text {...typography.caption} layout={FIELD_LABEL_LAYOUT}>
              SERVER
            </Text>
            <TextInput
              defaultValue={serverUrl}
              onTextChanged={(change) => setServerUrl(change.text)}
              placeholder="ws://host:8765"
              layout={INPUT_LAYOUT}
              style={{ cornerRadius: 12, background: inputBackground }}
            />
            <Text {...typography.caption} layout={FIELD_LABEL_LAYOUT}>
              NAME
            </Text>
            <TextInput
              defaultValue={name}
              onTextChanged={(change) => setName(change.text)}
              placeholder="name"
              layout={INPUT_LAYOUT}
              style={{ cornerRadius: 12, background: inputBackground }}
            />
          </Card>
          <Button title="Connect" onPress={connect} minWidth={160} />
        </ScrollViewContent>
      </ScrollView>
    </Container>
  );
};

const FIELD_LABEL_LAYOUT = { marginTop: layout.spacing } as const;
const INPUT_LAYOUT = { paddingHorizontal: 12 } as const;

function partsLabel(parts: readonly ScorePart[]): string {
  if (parts.length === 0) {
    return 'Waiting for a part';
  }
  return parts.length <= 2
    ? parts.map((part) => part.name).join(' · ')
    : `${parts[0].name} + ${parts.length - 1} more`;
}

function transportLine(
  bpm: number | undefined,
  playing: boolean,
  startBar: number,
  muted: boolean
): string {
  const facts = [
    bpm === undefined ? null : `${Math.round(bpm)} BPM`,
    playing ? 'playing' : startBar > 1 ? `starts at bar ${startBar}` : null,
    muted ? 'muted' : null,
  ];
  return facts.filter((fact) => fact !== null).join(' · ');
}

function myParts(score: Score, partIndices: readonly number[]): ScorePart[] {
  return partIndices.flatMap((index) =>
    score.parts[index] ? [score.parts[index]] : []
  );
}

export default Orchestra;
