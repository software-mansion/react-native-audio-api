import { AudioManager } from 'react-native-audio-api';

import { activateRecordingSession } from '../audioSessions';
import { DEFAULT_LOOP_COUNT } from '../constants';
import { formatPlaybackProgressStats } from '../helpers';
import type { StressScenario } from '../types';

/** Switching between playback and recording, and doing both at once. */
export const playAndRecordScenarios: StressScenario[] = [
  {
    title: 'Record To Playback Loop',
    run: async ({ harness, steps: { run, info } }) => {
      for (let cycle = 1; cycle <= DEFAULT_LOOP_COUNT; cycle += 1) {
        await run(
          `Cycle ${cycle}: record, decode, and play recorded audio`,
          async () => {
            const capture = await harness.performCleanRecording();
            const playbackStats = await harness.performCleanPlayback(
              capture.decodedBuffer,
              1.4,
              `Record To Playback Loop cycle ${cycle}`
            );
            info(
              `Cycle ${cycle} recorded file metadata`,
              `fileDuration=${capture.fileDurationSeconds.toFixed(3)}s, decodedDuration=${capture.decodedBuffer.duration.toFixed(3)}s, decodedLength=${capture.decodedBuffer.length}, path=${capture.path}`
            );
            info(
              `Cycle ${cycle} playback engine timing`,
              formatPlaybackProgressStats(playbackStats)
            );
          }
        );
      }
    },
  },
  {
    title: 'Playback To Record Loop',
    run: async ({ harness, steps: { run, info } }) => {
      for (let cycle = 1; cycle <= DEFAULT_LOOP_COUNT; cycle += 1) {
        await run(
          `Cycle ${cycle}: play bundled asset, then record and decode`,
          async () => {
            const { assetBuffer } = harness.resources.getReadyResources();
            const playbackStats = await harness.performCleanPlayback(
              assetBuffer,
              1.4,
              `Playback To Record Loop cycle ${cycle}`
            );
            info(
              `Cycle ${cycle} pre-record playback engine timing`,
              formatPlaybackProgressStats(playbackStats)
            );
            await harness.performCleanRecording();
          }
        );
      }
    },
  },
  {
    title: 'Full Duplex',
    run: async ({ harness, steps: { run, info } }) => {
      await run(
        'Record over playback; the recorder never stops the player',
        async () => {
          await activateRecordingSession();
          const capture = await harness.performFullDuplex('Full Duplex');
          info(
            'Recording made over playback',
            `${capture.path} (${capture.fileDurationSeconds.toFixed(2)}s)`
          );
          await AudioManager.setAudioSessionActivity(false);
        }
      );
    },
  },
];
