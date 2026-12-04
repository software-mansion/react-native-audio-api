import { useCallback, useEffect, useRef, useState } from 'react';
import {
  AudioManager,
  AudioRecorder,
  concatAudioFiles,
  FileFormat,
  type FileInfo,
  RecordingNotificationManager,
  useAudioInput,
} from 'nitro-audio-api';
import { ScrollView, ScrollViewContent, Text } from 'nitro-ui-renderer';

import { Container, Select, Spacer } from '../../components';
import { audioRecorder as Recorder, audioContext } from '../../singletons';
import { colors, layout, typography } from '../../styles';
import RecordingsList from './RecordingsList';
import { addRecording } from './recordingsStore';
import RecorderSheet from './RecorderSheet';
import { RecordingState } from './types';

// concatAudioFiles supports WAV, M4A, FLAC, ADTS, and OGG (Opus) — the formats
// recordable on both iOS and Android.
const RECORDING_EXTENSION = FileFormat.M4A;
const ROTATING_SIZE = 250_000;

const RECORDING_EXTENSION_NAME_MAP = {
  [FileFormat.Wav]: 'wav',
  [FileFormat.M4A]: 'm4a',
  [FileFormat.Flac]: 'flac',
  [FileFormat.OpusOgg]: 'ogg',
  [FileFormat.Adts]: 'aac',
};

/** Shows the recording notification, or re-renders it for a pause / resume. */
function setupNotification(paused: boolean) {
  RecordingNotificationManager.show({
    title: 'Recording Demo',
    contentText: paused ? 'Paused recording' : 'Recording...',
    paused,
    smallIconResourceName: 'logo',
    color: 0xff6200,
    showStopAction: true,
    deepLinkUri: 'audioapi-example://record',
    usesChronometer: true,
  });
}

function Record() {
  // Recover from "app disabled" state - recording can survive the app kill (android)
  const [state, setState] = useState<RecordingState>(() => {
    if (!AudioRecorder.isRecordingOngoing()) {
      return RecordingState.Idle;
    }
    return Recorder.isPaused()
      ? RecordingState.Paused
      : RecordingState.Recording;
  });
  const [hasPermissions, setHasPermissions] = useState<boolean>(false);
  const [isInterrupted, setIsInterrupted] = useState(false);
  const stateRef = useRef(state);
  const { availableInputs, currentInput, selectInput } = useAudioInput();
  const [sheetHeight, setSheetHeight] = useState(0);

  /** The latest failure, shown above the list: NitroUI has no alerts. */
  const [errorMessage, setError] = useState<string | null>(null);

  const systemDefaultInput = 'System default';
  const inputNames =
    availableInputs.length > 0
      ? availableInputs.map((device) => device.name)
      : [systemDefaultInput];
  const currentInputName = currentInput?.name ?? systemDefaultInput;

  const onSelectInput = async (name: string) => {
    const input = availableInputs.find((device) => device.name === name);
    if (!input) {
      return;
    }
    try {
      await selectInput(input);
    } catch (selectError) {
      setError(`Input Device Error: ${String(selectError)}`);
    }
  };

  const onStartRecording = useCallback(async () => {
    if (state !== RecordingState.Idle) {
      return;
    }

    setState(RecordingState.Starting);
    setError(null);

    if (!hasPermissions) {
      // A rejection (such as a missing usage description) counts as denied:
      // left uncaught, it would strand the screen in `Starting`.
      const permissionStatus =
        await AudioManager.requestRecordingPermissions().catch(
          (permissionError) => {
            console.error(permissionError);
            return 'Denied' as const;
          }
        );

      if (permissionStatus !== 'Granted') {
        setError("Recording permissions aren't granted");
        setState(RecordingState.Idle);
        return;
      }

      setHasPermissions(true);
    }

    AudioManager.setSystemOptions({
      ios: {
        category: 'playAndRecord',
        mode: 'default',
        options: [
          'defaultToSpeaker',
          'allowBluetoothA2DP',
          'allowBluetoothHFP',
          'mixWithOthers',
        ],
      },
    });

    try {
      await AudioManager.setAudioSessionActivity(true);
    } catch (error) {
      console.error(error);
      setError('Failed to activate audio session for recording.');
      setState(RecordingState.Idle);
      return;
    }

    try {
      await Recorder.start();
    } catch (error) {
      console.log('Recording start error:', error);
      setError(`Failed to start recording: ${(error as Error).message}`);
      setState(RecordingState.Idle);
      return;
    }

    setupNotification(false);
    setIsInterrupted(false);
    setState(RecordingState.Recording);
  }, [state, hasPermissions]);

  const onPauseRecording = useCallback(() => {
    Recorder.pause();
    setupNotification(true);
    setIsInterrupted(false);
    setState(RecordingState.Paused);
  }, []);

  const onResumeRecording = useCallback(() => {
    Recorder.resume();
    setupNotification(false);
    setState(RecordingState.Recording);
  }, []);

  const loadRecordedAudio = useCallback(async (paths: string[]) => {
    setState(RecordingState.Saving);

    const extension = RECORDING_EXTENSION_NAME_MAP[RECORDING_EXTENSION];
    try {
      const finalPath =
        paths.length > 1
          ? await concatAudioFiles(
              paths,
              paths[0].replace(/[^/]+$/, `recording.${extension}`)
            )
          : paths[0];
      addRecording(await audioContext.decodeAudioData(finalPath));
    } catch (error) {
      setError(`Failed to save the recording: ${String(error)}`);
    } finally {
      setState(RecordingState.Idle);
    }
  }, []);

  const onStopRecording = useCallback(async () => {
    let info: FileInfo | null = null;
    try {
      info = await Recorder.stop();
    } catch (error) {
      setError(`Failed to stop recording: ${(error as Error).message}`);
    }
    AudioRecorder.consumeLastRecordingResult();
    RecordingNotificationManager.hide();
    setIsInterrupted(false);
    setState(RecordingState.Saving);

    if (!info) {
      setState(RecordingState.Idle);
      return;
    }

    await loadRecordedAudio(info.paths);
  }, [loadRecordedAudio]);

  const onStopRecordingFromNotification = useCallback(async () => {
    const info = AudioRecorder.consumeLastRecordingResult();

    if (!info || info.paths.length === 0) {
      setState(RecordingState.Idle);
      return;
    }

    await loadRecordedAudio(info.paths);
  }, [loadRecordedAudio]);

  const onRecordPress = useCallback(() => {
    if (state === RecordingState.Idle) {
      onStartRecording();
    } else if (
      state === RecordingState.Recording ||
      state === RecordingState.Paused
    ) {
      onStopRecording();
    }
  }, [state, onStartRecording, onStopRecording]);

  const onPausePress = useCallback(() => {
    if (state === RecordingState.Recording) {
      onPauseRecording();
    } else if (state === RecordingState.Paused) {
      onResumeRecording();
    }
  }, [state, onPauseRecording, onResumeRecording]);

  useEffect(() => {
    stateRef.current = state;
  }, [state]);

  useEffect(() => {
    (async () => {
      const recordingPermissionStatus =
        await AudioManager.checkRecordingPermissions();

      if (recordingPermissionStatus === 'Granted') {
        setHasPermissions(true);
      }

      const notificationPermissionStatus =
        await AudioManager.checkNotificationPermissions();
      if (notificationPermissionStatus !== 'Granted') {
        const result = await AudioManager.requestNotificationPermissions();
        if (result !== 'Granted') {
          console.warn('Notification permissions are not granted');
        }
      }
    })();
  }, []);

  useEffect(() => {
    AudioManager.observeAudioInterruptions(true);

    const interruptionSubscription = AudioManager.addSystemEventListener(
      'interruption',
      (event) => {
        if (event.type === 'began') {
          if (stateRef.current === RecordingState.Recording) {
            setIsInterrupted(true);
          }
          return;
        }

        if (event.type === 'ended') {
          setIsInterrupted(false);
        }
      }
    );

    return () => {
      interruptionSubscription.remove();
      AudioManager.observeAudioInterruptions(false);
    };
  }, []);

  useEffect(() => {
    Recorder.onError((error) => {
      setError(`Recorder Error: ${error.message}`);
    });

    return () => {
      Recorder.clearOnError();
    };
  }, []);

  useEffect(() => {
    const pauseListener = RecordingNotificationManager.addEventListener(
      'recordingNotificationPause',
      () => {
        console.log('Notification pause action received');
        onPauseRecording();
      }
    );

    const resumeListener = RecordingNotificationManager.addEventListener(
      'recordingNotificationResume',
      () => {
        console.log('Notification resume action received');
        onResumeRecording();
      }
    );

    const stopListener = RecordingNotificationManager.addEventListener(
      'recordingNotificationStop',
      () => {
        console.log('Notification stop action received');
        onStopRecordingFromNotification();
      }
    );

    return () => {
      pauseListener.remove();
      resumeListener.remove();
      stopListener.remove();
    };
  }, [onPauseRecording, onResumeRecording, onStopRecordingFromNotification]);

  // Collect the files of a recording that was stopped natively while this screen was unmounted.
  useEffect(() => {
    if (AudioRecorder.isRecordingOngoing()) {
      return;
    }

    const info = AudioRecorder.consumeLastRecordingResult();
    if (info && info.paths.length > 0) {
      loadRecordedAudio(info.paths);
    }
  }, [loadRecordedAudio]);

  useEffect(() => {
    if (!AudioRecorder.isRecordingOngoing()) {
      Recorder.enableFileOutput({
        rotateIntervalBytes: ROTATING_SIZE,
        format: RECORDING_EXTENSION,
        fileName: 'my_recording',
      });
    }

    return () => {
      if (!AudioRecorder.isRecordingOngoing()) {
        AudioManager.setAudioSessionActivity(false);
      }
    };
  }, []);

  const isTakeRunning =
    state === RecordingState.Recording || state === RecordingState.Paused;

  return (
    <Container disablePadding>
      <ScrollView contentInsetAdjustmentBehavior="never" layout={{ flex: 1 }}>
        <ScrollViewContent
          layout={{
            flexGrow: 1,
            paddingHorizontal: layout.screenPadding,
            paddingBottom: sheetHeight + layout.screenPadding,
          }}
        >
          {/* The header's input menu of the React Native app, in the page. */}
          <Text
            {...typography.caption}
            layout={{ marginLeft: layout.cardRadius, marginBottom: 8 }}
          >
            INPUT
          </Text>
          <Select
            value={currentInputName}
            options={inputNames}
            onChange={onSelectInput}
          />
          {errorMessage !== null && (
            <Text
              fontSize={13}
              lineHeight={18}
              color={colors.danger}
              layout={{ marginTop: 12, marginHorizontal: 4 }}
            >
              {errorMessage}
            </Text>
          )}
          <Spacer.Vertical size={24} />
          <RecordingsList disabled={isTakeRunning} />
        </ScrollViewContent>
      </ScrollView>
      <RecorderSheet
        state={state}
        isInterrupted={isInterrupted}
        onRecordPress={onRecordPress}
        onPausePress={onPausePress}
        onCoveredHeightChange={setSheetHeight}
      />
    </Container>
  );
}

export default Record;
