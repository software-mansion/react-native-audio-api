import { useEffect, useRef, useState } from 'react';
import type { FC } from 'react';
import { Text } from 'nitro-ui-renderer';
import { AudioManager, useAudioInput } from 'nitro-audio-api';
import type {
  AudioBuffer,
  AudioBufferSourceNode,
  IOSMode,
  IOSOption,
} from 'nitro-audio-api';

import { Button, Card, Container, Select } from '../../components';
import { audioContext, audioRecorder } from '../../singletons';
import { colors, typography } from '../../styles';
import { activatePlaybackSession } from '../../utils/audio';

enum Status {
  Idle = 'Idle',
  LiveEcho = 'LiveEcho',
  Recording = 'Recording',
  Playback = 'Playback',
}

const REPLAY_RECORDING_MS = 5000;

/** Shows a failure on the screen: NitroUI has no alert dialog. */
type ReportError = (title: string, message: string) => void;

async function verifyPermissions(reportError: ReportError) {
  const recordingPermission = await AudioManager.requestRecordingPermissions();
  const notificationPermission =
    await AudioManager.requestNotificationPermissions();

  if (
    recordingPermission === 'Granted' &&
    notificationPermission === 'Granted'
  ) {
    return true;
  }

  reportError(
    'Insufficient permissions!',
    'You need to grant audio recording permissions to use this feature.'
  );
  return false;
}

async function activateRecordingSession(
  mode: IOSMode,
  options: IOSOption[],
  reportError: ReportError
) {
  AudioManager.setSystemOptions({
    ios: { category: 'playAndRecord', mode, options },
  });

  try {
    await AudioManager.setAudioSessionActivity(true);
    return true;
  } catch (error) {
    console.error('Failed to activate audio session:', error);
    reportError(
      'Audio Session Error',
      'Failed to activate audio session for recording.'
    );
    return false;
  }
}

async function startRecorder(reportError: ReportError) {
  try {
    await audioRecorder.start();
    return true;
  } catch (error) {
    reportError(
      'Recording Error',
      `Failed to start recording: ${(error as Error).message}`
    );
    return false;
  }
}

const Record: FC = () => {
  const { availableInputs, currentInput, selectInput } = useAudioInput();

  const [status, setStatus] = useState<Status>(Status.Idle);
  const [capturedBuffers, setCapturedBuffers] = useState<AudioBuffer[]>([]);
  const [error, setError] = useState<string | null>(null);
  const reportError: ReportError = (title, message) =>
    setError(`${title}: ${message}`);
  const sourceNodesRef = useRef<AudioBufferSourceNode[]>([]);
  const timeoutRef = useRef<ReturnType<typeof setTimeout> | null>(null);
  /**
   * The recorder and context are app-wide singletons the Recorder demo also
   * uses, so unmounting only stops what this screen started.
   */
  const ownsRecorderRef = useRef(false);

  const scheduleTimeout = (callback: () => void, delayMs: number) => {
    if (timeoutRef.current) {
      clearTimeout(timeoutRef.current);
    }
    timeoutRef.current = setTimeout(callback, delayMs);
  };

  const releaseReplaySources = () => {
    sourceNodesRef.current.forEach((source) => source.disconnect());
    sourceNodesRef.current = [];
  };

  const startEcho = async () => {
    setError(null);
    if (
      !(await verifyPermissions(reportError)) ||
      !(await activateRecordingSession(
        'voiceChat',
        ['allowBluetoothHFP'],
        reportError
      ))
    ) {
      return;
    }

    if (audioContext.state === 'suspended') {
      await audioContext.resume();
    }

    if (audioContext.state !== 'running') {
      reportError(
        'Audio Context Error',
        `Audio context is not running. Current state: ${audioContext.state}`
      );
      return;
    }

    audioRecorder.connect(audioContext, audioContext.destination);
    ownsRecorderRef.current = true;

    if (await startRecorder(reportError)) {
      setStatus(Status.LiveEcho);
    }
  };

  /** Stops the recording and suspends the shared context, without closing it. */
  const stopEcho = async () => {
    await audioRecorder.stop();
    audioContext.suspend();

    audioRecorder.disconnect();
    ownsRecorderRef.current = false;
    setStatus(Status.Idle);
    await AudioManager.setAudioSessionActivity(false);
  };

  const startRecordForReplay = async () => {
    setError(null);
    if (
      !(await verifyPermissions(reportError)) ||
      !(await activateRecordingSession(
        'default',
        ['allowBluetoothA2DP', 'allowBluetoothHFP'],
        reportError
      ))
    ) {
      return;
    }

    setCapturedBuffers([]);

    try {
      audioRecorder.onAudioReady(
        {
          sampleRate: audioContext.sampleRate,
          channelCount: 1,
          bufferLength: 4096,
        },
        ({ buffer }) => {
          setCapturedBuffers((prevBuffers) => [...prevBuffers, buffer]);
        }
      );
    } catch (callbackError) {
      reportError(
        'Recorder Error',
        `Failed to set audio ready callback: ${(callbackError as Error).message}`
      );
      return;
    }

    ownsRecorderRef.current = true;
    if (!(await startRecorder(reportError))) {
      return;
    }

    setStatus(Status.Recording);

    scheduleTimeout(async () => {
      audioRecorder.stop();
      audioRecorder.clearOnAudioReady();
      ownsRecorderRef.current = false;
      await AudioManager.setAudioSessionActivity(false);
      setStatus(Status.Idle);
    }, REPLAY_RECORDING_MS);
  };

  const onStartReplay = async () => {
    setError(null);
    try {
      await activatePlaybackSession();
    } catch (sessionError) {
      console.error('Failed to activate audio session:', sessionError);
      reportError(
        'Audio Session Error',
        'Failed to activate audio session for playback.'
      );
      return;
    }

    if (audioContext.state === 'suspended') {
      await audioContext.resume();
    }

    releaseReplaySources();
    const replayStart = audioContext.currentTime;
    let nextStartAt = replayStart + 1;

    capturedBuffers.forEach((buffer) => {
      const source = audioContext.createBufferSource();
      source.buffer = buffer;
      source.connect(audioContext.destination);
      source.start(nextStartAt);
      nextStartAt += buffer.duration;
      sourceNodesRef.current.push(source);
    });

    setStatus(Status.Playback);

    scheduleTimeout(
      async () => {
        releaseReplaySources();
        await audioContext.suspend();
        await AudioManager.setAudioSessionActivity(false);
        setStatus(Status.Idle);
      },
      (nextStartAt - replayStart) * 1000
    );
  };

  const onSelect = async (id: string) => {
    const input = availableInputs.find((d) => d.id === id);

    if (!input) {
      return;
    }

    try {
      await selectInput(input);
    } catch (selectError) {
      // Android refuses a switch while a recorder is running, and either
      // platform refuses a device that went away between listing and picking.
      reportError('Input Device Error', String(selectError));
    }
  };

  useEffect(() => {
    return () => {
      if (timeoutRef.current) {
        clearTimeout(timeoutRef.current);
      }
      sourceNodesRef.current.forEach((source) => source.disconnect());

      if (ownsRecorderRef.current) {
        audioRecorder.stop();
        audioRecorder.clearOnAudioReady();
        audioRecorder.disconnect();
      }
    };
  }, []);

  return (
    <Container layout={{ gap: 24 }}>
      <Text {...typography.sectionTitle} textAlign="center">
        {`Status: ${status}`}
      </Text>
      {error && (
        <Text color={colors.danger} fontSize={13} textAlign="center">
          {error}
        </Text>
      )}
      <Select
        value={currentInput?.id ?? ''}
        onChange={onSelect}
        options={availableInputs.map((d) => d.id)}
      />
      <Card layout={section}>
        <Text {...typography.sectionTitle}>Echo</Text>
        <Button title="Start Recording" onPress={startEcho} />
        <Button title="Stop Recording" onPress={stopEcho} />
      </Card>
      <Card layout={section}>
        <Text {...typography.sectionTitle}>Record & replay</Text>
        <Button title="Record for Replay" onPress={startRecordForReplay} />
        <Button title="Replay" onPress={onStartReplay} />
      </Card>
    </Container>
  );
};

export default Record;

const section = { alignItems: 'center', gap: 12 } as const;
