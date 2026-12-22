import {
  AudioManager,
  FileFormat,
  getAudioDuration,
} from 'react-native-audio-api';

import { sleep } from '../../sleep';
import { activateRecordingSession } from '../audioSessions';
import { ROTATION_INTERVAL_BYTES, ROTATION_RECORDING_MS } from '../constants';
import { check } from '../helpers';
import type { StressScenario } from '../types';
import { recordFormats } from './recordFormats';

/** What the recorder writes to disk. */
export const fileScenarios: StressScenario[] = [
  {
    title: 'File Formats',
    run: (env) =>
      recordFormats(env, [
        FileFormat.Wav,
        FileFormat.M4A,
        FileFormat.Adts,
        FileFormat.Flac,
        FileFormat.OpusOgg,
      ]),
  },
  {
    title: 'File Rotation',
    run: async ({ harness, steps: { run, info } }) => {
      await run('Split one recording into readable files', async () => {
        const { resources } = harness;
        const { recorder } = resources.getReadyResources();
        resources.enableFileOutput({
          format: FileFormat.Wav,
          rotateIntervalBytes: ROTATION_INTERVAL_BYTES,
        });
        await activateRecordingSession();
        resources.configureRecorderTap();
        await resources.startRecording();
        await harness.waitForMoreRecordingCallbacks(1);
        await sleep(ROTATION_RECORDING_MS);
        const { paths, duration, incompleteFiles } = await recorder.stop();
        recorder.clearOnAudioReady();

        check(paths.length >= 2, `stop() returned ${paths.length} file(s)`);
        check(
          !incompleteFiles?.length,
          `Incomplete files: ${JSON.stringify(incompleteFiles)}`
        );
        let summedDuration = 0;
        for (const path of paths) {
          summedDuration += await getAudioDuration(path);
        }
        check(
          Math.abs(summedDuration - duration) <= 0.3,
          `The files hold ${summedDuration.toFixed(3)}s, stop() reported ${duration.toFixed(3)}s`
        );
        info('Files', `${paths.length} files, ${duration.toFixed(3)}s`);

        resources.enableFileOutput();
        await AudioManager.setAudioSessionActivity(false);
      });
    },
  },
  {
    title: 'iOS File Formats',
    platform: 'ios',
    run: (env) =>
      recordFormats(env, [
        FileFormat.Caf,
        FileFormat.Aiff,
        FileFormat.Alac,
        FileFormat.Ulaw,
        FileFormat.Alaw,
      ]),
  },
  {
    title: 'Android File Formats',
    platform: 'android',
    run: (env) =>
      recordFormats(env, [FileFormat.OpusWebm, FileFormat.VorbisWebm]),
  },
];
