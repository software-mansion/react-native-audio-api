import { useEffect, useRef, useState } from 'react';
import type { FC } from 'react';
import { Platform } from 'nitro-ui-core';
import { ScrollView, ScrollViewContent, Text, View } from 'nitro-ui-renderer';
import { AudioContext, AudioManager, AudioRecorder } from 'nitro-audio-api';
import type {
  AndroidAudioMode,
  AndroidInputPreset,
  AndroidOutputProfile,
  AudioBufferSourceNode,
  IOSMode,
} from 'nitro-audio-api';

import { voiceSample } from '../../assets/audio';
import { Button, Card, Container } from '../../components';
import { colors, layout, typography } from '../../styles';
import { activatePlaybackSession } from '../../utils/audio';

interface SetupText {
  title: string;
  description: string;
}

interface AndroidEchoConfig extends SetupText {
  androidMode?: AndroidAudioMode;
  /**
   * Routes voice-communication output to the speaker via setCommunicationDevice
   * without a session.
   */
  requestSpeakerWithoutSession?: boolean;
  outputProfile: AndroidOutputProfile;
  inputPreset: AndroidInputPreset;
}

interface IOSEchoConfig extends SetupText {
  iosMode: IOSMode;
  voiceProcessing: boolean;
}

interface EchoSetup {
  key: string;
  android: AndroidEchoConfig;
  ios: IOSEchoConfig;
}

const ECHO_SETUPS: EchoSetup[] = [
  {
    key: 'sessionAndVoiceStreams',
    android: {
      title: 'Session + voice streams',
      description:
        'inCommunication session routed to the speaker, voiceCommunication output and input',
      androidMode: 'inCommunication',
      outputProfile: 'voiceCommunication',
      inputPreset: 'voiceCommunication',
    },
    ios: {
      title: 'voiceChat + voice processing',
      description:
        'playAndRecord with voiceChat mode on the speaker, recorder voice processing on',
      iosMode: 'voiceChat',
      voiceProcessing: true,
    },
  },
  {
    key: 'voiceStreamsOnly',
    android: {
      title: 'Voice streams, no session',
      description:
        'voiceCommunication output and input, normal audio mode, speaker requested with setCommunicationDevice',
      requestSpeakerWithoutSession: true,
      outputProfile: 'voiceCommunication',
      inputPreset: 'voiceCommunication',
    },
    ios: {
      title: 'Voice processing, default mode',
      description:
        'playAndRecord with default mode on the speaker, recorder voice processing on',
      iosMode: 'default',
      voiceProcessing: true,
    },
  },
  {
    key: 'noEchoCancellation',
    android: {
      title: 'No echo cancellation',
      description:
        'media output, voiceRecognition input (platform default), normal audio mode',
      outputProfile: 'media',
      inputPreset: 'voiceRecognition',
    },
    ios: {
      title: 'No echo cancellation',
      description:
        'playAndRecord with default mode on the speaker, recorder voice processing off',
      iosMode: 'default',
      voiceProcessing: false,
    },
  },
];

const variantOf = (setup: EchoSetup): SetupText =>
  Platform.OS === 'ios' ? setup.ios : setup.android;

const HINT = Platform.select({
  ios: 'Stay silent, keep the phone on the table, and set the volume to maximum. Voice processing also lowers the playback volume, so use Replay to hear how much of the drop is cancelled echo.',
  android:
    'Stay silent, keep the phone on the table, and set both media and call volume to maximum: the voice setups play at call volume.',
});

const NOISE_FLOOR_SECONDS = 1.5;
const PLAYBACK_SECONDS = 5;
// Skips the start of playback so output latency does not dilute the echo level.
const PLAYBACK_SETTLE_SECONDS = 0.3;
const RECORDER_CHUNK_FRAMES = 2048;

interface EchoResult {
  setup: EchoSetup;
  noiseFloorDb: number;
  echoDb: number;
  samples: Float32Array<ArrayBuffer>;
  sampleRate: number;
}

const wait = (ms: number) =>
  new Promise<void>((resolve) => setTimeout(resolve, ms));

const rmsDb = (samples: Float32Array, from: number, to: number) => {
  let sumOfSquares = 0;
  const end = Math.min(to, samples.length);
  for (let i = from; i < end; i++) {
    sumOfSquares += samples[i] * samples[i];
  }
  const rms = Math.sqrt(sumOfSquares / Math.max(1, end - from));
  return 20 * Math.log10(Math.max(rms, 1e-9));
};

const concatChunks = (chunks: Float32Array[]) => {
  const samples = new Float32Array(
    chunks.reduce((length, chunk) => length + chunk.length, 0)
  );
  let offset = 0;
  chunks.forEach((chunk) => {
    samples.set(chunk, offset);
    offset += chunk.length;
  });
  return samples;
};

const formatDb = (db: number) => `${db.toFixed(1)} dBFS`;

async function recordEcho(setup: EchoSetup): Promise<EchoResult> {
  const { android, ios } = setup;
  AudioManager.setSystemOptions({
    ios: {
      category: 'playAndRecord',
      mode: ios.iosMode,
      // playAndRecord routes to the receiver unless told otherwise.
      options: ['defaultToSpeaker'],
    },
    android: {
      mode: android.androidMode,
      communicationDevice: android.androidMode ? 'speaker' : undefined,
    },
  });
  // Without android.mode this only activates the iOS session; Android no-ops.
  await AudioManager.setAudioSessionActivity(true);
  if (Platform.OS === 'android' && android.requestSpeakerWithoutSession) {
    await AudioManager.setCommunicationDevice('speaker');
  }

  const context = new AudioContext({
    androidOutputProfile: android.outputProfile,
  });
  const recorder = new AudioRecorder({
    androidInputPreset: android.inputPreset,
    iosVoiceProcessing: ios.voiceProcessing,
  });
  let source: AudioBufferSourceNode | null = null;

  try {
    const voice = await context.decodeAudioData(voiceSample);
    if (context.state === 'suspended') {
      await context.resume();
    }

    const chunks: Float32Array[] = [];
    recorder.onAudioReady(
      {
        sampleRate: context.sampleRate,
        channelCount: 1,
        bufferLength: RECORDER_CHUNK_FRAMES,
      },
      (event) => chunks.push(event.buffer.getChannelData(0).slice())
    );

    await recorder.start();

    await wait(NOISE_FLOOR_SECONDS * 1000);
    const playbackStartFrame = chunks.reduce(
      (length, chunk) => length + chunk.length,
      0
    );

    source = context.createBufferSource();
    source.buffer = voice;
    source.loop = true;
    source.connect(context.destination);
    source.start();
    await wait(PLAYBACK_SECONDS * 1000);

    source.stop();
    await recorder.stop();

    const samples = concatChunks(chunks);
    const settleFrames = Math.round(
      PLAYBACK_SETTLE_SECONDS * context.sampleRate
    );
    return {
      setup,
      noiseFloorDb: rmsDb(samples, 0, playbackStartFrame),
      echoDb: rmsDb(samples, playbackStartFrame + settleFrames, samples.length),
      samples,
      sampleRate: context.sampleRate,
    };
  } finally {
    source?.stop();
    recorder.clearOnAudioReady();
    if (recorder.isRecording()) {
      await recorder.stop();
    }
    await context.close();
    await AudioManager.setAudioSessionActivity(false).catch(() => {});
  }
}

const EchoCancellation: FC = () => {
  const [runningSetup, setRunningSetup] = useState<string | null>(null);
  const [results, setResults] = useState<EchoResult[]>([]);
  const [error, setError] = useState<string | null>(null);
  const replayContextRef = useRef<AudioContext | null>(null);

  useEffect(
    () => () => {
      replayContextRef.current?.close();
      replayContextRef.current = null;
    },
    []
  );

  const runSetup = async (setup: EchoSetup) => {
    setError(null);
    const permission = await AudioManager.requestRecordingPermissions();
    if (permission !== 'Granted') {
      setError(`Recording permission: ${permission}`);
      return;
    }

    setRunningSetup(setup.key);
    try {
      const result = await recordEcho(setup);
      setResults((previous) => [
        result,
        ...previous.filter((entry) => entry.setup.key !== setup.key),
      ]);
    } catch (runError) {
      setError(
        `${variantOf(setup).title} failed: ${runError instanceof Error ? runError.message : String(runError)}`
      );
    } finally {
      setRunningSetup(null);
    }
  };

  // Replays as plain media playback so every recording is heard at the same
  // volume, without voice processing.
  const replay = async (result: EchoResult) => {
    await activatePlaybackSession();

    replayContextRef.current?.close();
    const context = new AudioContext({ androidOutputProfile: 'media' });
    replayContextRef.current = context;

    const buffer = context.createBuffer(
      1,
      result.samples.length,
      result.sampleRate
    );
    buffer.copyToChannel(result.samples, 0);
    const source = context.createBufferSource();
    source.buffer = buffer;
    source.connect(context.destination);
    source.start();
  };

  return (
    <Container>
      <ScrollView layout={{ flex: 1 }}>
        <ScrollViewContent
          layout={{ paddingBottom: 48, gap: layout.spacing * 1.5 }}
        >
          <Text {...typography.hint}>
            {`Each run records ${NOISE_FLOOR_SECONDS} s of silence, then ${PLAYBACK_SECONDS} s while the voice sample plays on the speaker. ${HINT} The smaller the rise above the floor, the more echo was cancelled.`}
          </Text>
          {ECHO_SETUPS.map((setup) => (
            <Card key={setup.key} layout={cardRow}>
              <View layout={setupText}>
                <Text {...setupTitle}>{variantOf(setup).title}</Text>
                <Text {...typography.hint}>
                  {variantOf(setup).description}
                </Text>
              </View>
              <Button
                title={runningSetup === setup.key ? 'Recording…' : 'Run'}
                onPress={() => runSetup(setup)}
                disabled={runningSetup !== null}
              />
            </Card>
          ))}
          {error && <Text color={colors.danger}>{error}</Text>}
          {results.map((result) => (
            <Card
              key={result.setup.key}
              layout={cardRow}
              style={{ background: colors.recess }}
            >
              <View layout={setupText}>
                <Text {...setupTitle}>{variantOf(result.setup).title}</Text>
                <Text color={colors.textSecondary} fontSize={12}>
                  {`floor ${formatDb(result.noiseFloorDb)} · playback ${formatDb(result.echoDb)}`}
                </Text>
                <Text color={colors.yellow} fontSize={13}>
                  {`echo rises ${(result.echoDb - result.noiseFloorDb).toFixed(1)} dB above the floor`}
                </Text>
              </View>
              <Button
                title="Replay"
                onPress={() => replay(result)}
                disabled={runningSetup !== null}
              />
            </Card>
          ))}
        </ScrollViewContent>
      </ScrollView>
    </Container>
  );
};

const cardRow = {
  flexDirection: 'row',
  alignItems: 'center',
  gap: layout.spacing * 1.5,
} as const;

const setupText = { flex: 1, gap: 2 } as const;

const setupTitle = {
  color: colors.textPrimary,
  fontWeight: 'semibold',
} as const;

export default EchoCancellation;
