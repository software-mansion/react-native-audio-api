import { useNavigation } from '@react-navigation/native';
import React, { FC, useEffect, useLayoutEffect, useRef, useState } from 'react';
import { StyleSheet, Text, View } from 'react-native';
import { Audio, AudioManager } from 'react-native-audio-api';
import type { AudioTagHandle } from 'react-native-audio-api';

import { Card, Container, LabeledRow, ProgressBar, RoundButton, SegmentedControl, Slider, Switch } from '../../components';
import type { SegmentedControlOption } from '../../components';
import { layout, typography } from '../../styles';
import {
  activatePlaybackSession,
  useAudioContext,
  useDecodedAudio,
} from '../../utils/audio';
import { formatClock } from '../../utils/formatClock';
import speech from '../AudioPlayback/voice-sample-landing.mp3';
import ChunkPlayer from './ChunkPlayer';

type PlayerKind = 'tag' | 'source' | 'chain';
type ChunkDuration = '0.1' | '0.25' | '1' | '3';

interface Settings {
  kind: PlayerKind;
  playbackRate: number;
  keepPitch: boolean;
  chunkDuration: ChunkDuration;
}

const playerOptions: SegmentedControlOption<PlayerKind>[] = [
  { value: 'tag', label: 'Audio tag' },
  { value: 'source', label: 'Buffer source' },
  { value: 'chain', label: 'Chain' },
];

const chunkOptions: SegmentedControlOption<ChunkDuration>[] = [
  { value: '0.1', label: '0.1 s' },
  { value: '0.25', label: '0.25 s' },
  { value: '1', label: '1 s' },
  { value: '3', label: '3 s' },
];

const hints: Record<PlayerKind, string> = {
  tag: 'Decodes the file while it plays.',
  source: 'One source plays the whole decoded buffer.',
  chain:
    'The buffer is cut into chunks, often in the middle of a word. Each has its own source, so every seam should be inaudible.',
};

const positionInterval = 100;

/**
 * The same speech through every player that stretches time, to compare them by
 * ear. Switching the player or a setting goes on from the current position.
 */
const TimeStretching: FC = () => {
  const [settings, setSettings] = useState<Settings>({
    kind: 'tag',
    playbackRate: 1.5,
    keepPitch: true,
    chunkDuration: '0.25',
  });
  const [isPlaying, setIsPlaying] = useState(false);
  const [position, setPosition] = useState(0);

  const navigation = useNavigation('TimeStretching');
  const audioContext = useAudioContext();
  const buffer = useDecodedAudio(audioContext, speech);
  const audioRef = useRef<AudioTagHandle>(null);

  const onEnded = () => {
    setIsPlaying(false);
    setPosition(0);
  };
  const [player] = useState(() => new ChunkPlayer(audioContext, onEnded));

  useLayoutEffect(() => {
    navigation.setOptions({ fullScreenGestureEnabled: false });
  }, [navigation]);

  useEffect(() => {
    activatePlaybackSession().catch((error) =>
      console.warn('Failed to activate the audio session', error)
    );
    return () => {
      player.stop();
      AudioManager.setAudioSessionActivity(false);
    };
  }, [player]);

  const isTag = settings.kind === 'tag';

  useEffect(() => {
    if (!isPlaying || isTag) {
      return;
    }
    const interval = setInterval(
      () => setPosition(player.getPosition()),
      positionInterval
    );
    return () => clearInterval(interval);
  }, [isPlaying, isTag, player]);

  const start = (from: number, { kind, ...options }: Settings) => {
    setPosition(from);
    setIsPlaying(true);
    if (kind !== 'tag') {
      player.play({
        ...options,
        buffer: buffer!,
        position: from,
        pitchCorrection: options.keepPitch,
        chunkDuration:
          kind === 'source' ? Infinity : Number(options.chunkDuration),
      });
      return;
    }
    const tag = audioRef.current!;
    tag.setPlaybackRate(options.playbackRate);
    tag.setPreservesPitch(options.keepPitch);
    tag.seekToTime(from);
    tag.play().catch((error) => {
      console.warn('Failed to play the audio tag', error);
      setIsPlaying(false);
    });
  };

  /** Returns the position it stopped at. */
  const stop = (): number => {
    const stoppedAt = isPlaying && !isTag ? player.getPosition() : position;
    player.stop();
    audioRef.current?.pause();
    setIsPlaying(false);
    setPosition(stoppedAt);
    return stoppedAt;
  };

  const restart = (change: Partial<Settings>) => {
    const next = { ...settings, ...change };
    setSettings(next);
    if (isPlaying) {
      start(stop(), next);
    }
  };

  const changePlaybackRate = (playbackRate: number) => {
    setSettings({ ...settings, playbackRate });
    player.setPlaybackRate(playbackRate);
    audioRef.current?.setPlaybackRate(playbackRate);
  };

  const seekTo = (seconds: number) => {
    if (isPlaying) {
      stop();
      start(seconds, settings);
    } else {
      setPosition(seconds);
    }
  };

  const duration = buffer?.duration ?? 0;

  return (
    <Container style={styles.content}>
      <Audio
        ref={audioRef}
        source={speech}
        context={audioContext}
        onPositionChange={(seconds) => {
          if (isPlaying && isTag) {
            setPosition(seconds);
          }
        }}
        onEnded={onEnded}
      />

      <SegmentedControl
        options={playerOptions}
        value={settings.kind}
        onChange={(kind) => restart({ kind })}
      />
      <Text style={[typography.hint, styles.hint]}>{hints[settings.kind]}</Text>

      <Card>
        <ProgressBar
          progress={duration ? position / duration : 0}
          onSeek={(progress) => seekTo(progress * duration)}
        />
        <View style={styles.times}>
          <Text style={typography.hint}>{formatClock(position)}</Text>
          <Text style={typography.hint}>{formatClock(duration)}</Text>
        </View>
        <View style={styles.transport}>
          <RoundButton
            icon="skip-back"
            variant="glass"
            size={48}
            accessibilityLabel="Play from the start"
            disabled={!buffer}
            onPress={() => {
              stop();
              start(0, settings);
            }}
          />
          <RoundButton
            icon={isPlaying ? 'pause' : 'play'}
            accessibilityLabel={isPlaying ? 'Pause' : 'Play'}
            loading={!buffer}
            disabled={!buffer}
            onPress={() => (isPlaying ? stop() : start(position, settings))}
          />
          {/* Keeps the play button centred. */}
          <View style={styles.transportSpacer} />
        </View>
      </Card>

      <Slider
        label="Playback rate"
        min={0.25}
        max={4}
        step={0.05}
        scale="logarithmic"
        value={settings.playbackRate}
        onValueChange={changePlaybackRate}
      />
      <LabeledRow label="Keep pitch">
        <Switch
          testID="keep-pitch"
          value={settings.keepPitch}
          onValueChange={(keepPitch) => restart({ keepPitch })}
        />
      </LabeledRow>
      {settings.kind === 'chain' && (
        <LabeledRow label="Chunk length">
          <SegmentedControl
            options={chunkOptions}
            value={settings.chunkDuration}
            onChange={(chunkDuration) => restart({ chunkDuration })}
          />
        </LabeledRow>
      )}
    </Container>
  );
};

export default TimeStretching;

const styles = StyleSheet.create({
  content: {
    gap: layout.screenPadding,
  },
  hint: {
    // Two lines, so that the controls stay put when the player changes.
    minHeight: 36,
  },
  times: {
    flexDirection: 'row',
    justifyContent: 'space-between',
  },
  transport: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'center',
    gap: 24,
  },
  transportSpacer: {
    width: 48,
  },
});
