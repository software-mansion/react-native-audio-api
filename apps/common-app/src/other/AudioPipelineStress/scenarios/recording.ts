import { AudioRecorder } from 'react-native-audio-api';
import type { AndroidInputPreset } from 'react-native-audio-api';

import { BUFFER_LENGTH, RECORDING_CALLBACK_TIMEOUT_MS } from '../constants';
import { check, waitForCondition } from '../helpers';
import { runRecorderTorture } from '../recorderTorture';
import type { StressScenario } from '../types';

const INPUT_PRESETS: AndroidInputPreset[] = [
  'generic',
  'camcorder',
  'voiceRecognition',
  'voiceCommunication',
  'unprocessed',
  'voicePerformance',
];
/**
 * Records briefly with a recorder of its own, since a preset is fixed at
 * construction.
 */
async function recordWithPreset(
  androidInputPreset: AndroidInputPreset,
  sampleRate: number
): Promise<void> {
  const recorder = new AudioRecorder({ androidInputPreset });
  let callbackCount = 0;
  recorder.onAudioReady(
    { sampleRate, channelCount: 1, bufferLength: BUFFER_LENGTH },
    () => {
      callbackCount += 1;
    }
  );

  try {
    await recorder.start();
    await waitForCondition(
      () => callbackCount >= 2,
      RECORDING_CALLBACK_TIMEOUT_MS,
      () =>
        `${androidInputPreset}: the recorder delivered ${callbackCount} buffer(s)`
    );
    check(
      recorder.getCurrentDuration() > 0,
      `${androidInputPreset}: the duration did not grow`
    );
  } finally {
    if (recorder.isRecording() || recorder.isPaused()) {
      await recorder.stop();
    }
    recorder.clearOnAudioReady();
  }
}

/** The recorder on its own. */
export const recordingScenarios: StressScenario[] = [
  {
    title: 'Record Warmup',
    run: async ({ harness, steps: { run, info } }) => {
      await run('Record briefly, then decode output', async () => {
        const capture = await harness.performCleanRecording();
        info(
          'Decoded recording metadata',
          `${capture.path} (${capture.fileDurationSeconds.toFixed(2)}s)`
        );
      });
    },
  },
  { title: 'Recorder Torture', run: runRecorderTorture },
  {
    title: 'Input Presets',
    platform: 'android',
    run: async ({ harness, steps: { run } }) => {
      const { context } = harness.resources.getReadyResources();
      for (const preset of INPUT_PRESETS) {
        await run(`Record with the ${preset} preset`, () =>
          recordWithPreset(preset, context.sampleRate)
        );
      }
    },
  },
];
