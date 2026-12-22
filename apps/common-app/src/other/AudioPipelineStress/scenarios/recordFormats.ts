import { AudioManager, FileFormat } from 'react-native-audio-api';

import { describeError } from '../../AudioIOPlayground/log';
import type { ScenarioEnv } from '../types';

/**
 * What AndroidEncoder says when this device has no encoder for a format, or one
 * that refuses the recording's layout: a limit of the device, not a failure.
 */
const DEVICE_REFUSAL = /No system encoder available|encoder does not accept/;

/** Records a short file in each format and decodes it back. */
export async function recordFormats(
  { harness, steps: { run, info } }: ScenarioEnv,
  formats: FileFormat[]
): Promise<void> {
  const { resources } = harness;

  for (const format of formats) {
    const name = FileFormat[format];
    await run(`Record and decode ${name}`, async () => {
      try {
        resources.enableFileOutput({ format });
        const capture = await harness.performCleanRecording();
        info(
          `${name} durations`,
          `file=${capture.fileDurationSeconds.toFixed(3)}s, decoded=${capture.decodedBuffer.duration.toFixed(3)}s`
        );
      } catch (error) {
        const message = describeError(error);
        if (!DEVICE_REFUSAL.test(message)) {
          throw error;
        }
        info(`${name} is not available on this device`, message);
        resources.recorder?.clearOnAudioReady();
        await AudioManager.setAudioSessionActivity(false);
      }
      resources.enableFileOutput();
    });
  }
}
