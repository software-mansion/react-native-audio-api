import { AudioContext, AudioManager } from 'react-native-audio-api';
import type {
  AndroidOutputProfile,
  AudioBufferSourceNode,
  AudioContextLatencyCategory,
} from 'react-native-audio-api';

import { sleep } from '../../sleep';
import { activatePlaybackSession } from '../audioSessions';
import {
  CLOCK_HOLD_TOLERANCE_SECONDS,
  CONTEXT_CHURN_COUNT,
  LONG_PLAYBACK_SECONDS,
  PARALLEL_CONTEXT_COUNT,
  PLAYBACK_PROGRESS_TIMEOUT_MS,
  PLAYBACK_STALL_WINDOW_MS,
  SHORT_PLAYBACK_MS,
  SOURCE_CHURN_COUNT,
  SUSPEND_TOGGLE_COUNT,
} from '../constants';
import {
  check,
  formatPlaybackProgressStats,
  getPlaybackProgressThreshold,
  rejectionOf,
  waitForCondition,
} from '../helpers';
import type { StressScenario } from '../types';

const LATENCY_HINTS: AudioContextLatencyCategory[] = [
  'interactive',
  'balanced',
  'playback',
];
const OUTPUT_PROFILES: AndroidOutputProfile[] = [
  'media',
  'game',
  'voiceCommunication',
];

/** Sources and contexts. Runs without a microphone, so nothing here may record. */
export const playbackScenarios: StressScenario[] = [
  {
    title: 'Playback Warmup',
    run: async ({ harness, steps: { run, info } }) => {
      await run('Activate playback session', activatePlaybackSession);
      await run('Play bundled asset and observe progress', async () => {
        const { assetBuffer, playback } = harness.resources.getReadyResources();
        await playback.play(assetBuffer, 1.4);
        const playbackStats = await harness.waitForPlaybackProgress(
          getPlaybackProgressThreshold(1.4),
          'Playback Warmup'
        );
        await sleep(SHORT_PLAYBACK_MS);
        playback.stop();
        info(
          'Playback engine timing',
          formatPlaybackProgressStats(playbackStats)
        );
      });
      await run('Deactivate playback session', () =>
        AudioManager.setAudioSessionActivity(false)
      );
    },
  },
  {
    title: 'Source Churn',
    run: async ({ harness, steps: { run } }) => {
      await run(
        `Schedule ${SOURCE_CHURN_COUNT} overlapping sources; every onended arrives`,
        async () => {
          const { assetBuffer, context } =
            harness.resources.getReadyResources();
          await activatePlaybackSession();
          await context.resume();

          let endedCount = 0;
          const startAt = context.currentTime + 0.1;
          const sources: AudioBufferSourceNode[] = [];
          try {
            for (let index = 0; index < SOURCE_CHURN_COUNT; index += 1) {
              const source = context.createBufferSource();
              sources.push(source);
              source.buffer = assetBuffer;
              source.onended = () => {
                endedCount += 1;
              };
              source.connect(context.destination);
              source.start(startAt + index * 0.01, 0, 0.05);
              // Every third one is stopped before it was due to start.
              if (index % 3 === 0) {
                source.stop();
              }
            }

            await waitForCondition(
              () => endedCount === SOURCE_CHURN_COUNT,
              PLAYBACK_PROGRESS_TIMEOUT_MS,
              () =>
                `${endedCount} of ${SOURCE_CHURN_COUNT} sources fired onended`
            );
          } finally {
            sources.forEach((source) => {
              source.onended = null;
              source.disconnect();
            });
          }
          await AudioManager.setAudioSessionActivity(false);
        }
      );
    },
  },
  {
    title: 'Context Suspend And Resume',
    run: async ({ harness, steps: { run } }) => {
      await run('Suspend holds the clock, resume continues it', async () => {
        const { assetBuffer, context, playback } =
          harness.resources.getReadyResources();
        await activatePlaybackSession();
        await playback.play(assetBuffer, LONG_PLAYBACK_SECONDS);
        await harness.waitForMorePlayback('Before suspend');

        await context.suspend();
        check(
          context.state === 'suspended',
          `The context reads ${context.state} after suspend()`
        );
        const heldAt = context.currentTime;
        await sleep(PLAYBACK_STALL_WINDOW_MS);
        const drift = context.currentTime - heldAt;
        check(
          drift <= CLOCK_HOLD_TOLERANCE_SECONDS,
          `The clock ran ${drift.toFixed(3)}s while suspended`
        );

        await context.resume();
        await harness.waitForMorePlayback('After resume');
      });
      await run(
        `Toggle suspend and resume ${SUSPEND_TOGGLE_COUNT} times without awaiting`,
        async () => {
          const { context, playback } = harness.resources.getReadyResources();
          const toggles: Promise<undefined>[] = [];
          for (let index = 0; index < SUSPEND_TOGGLE_COUNT; index += 1) {
            toggles.push(context.suspend(), context.resume());
          }
          await Promise.all(toggles);

          check(
            context.state === 'running',
            `The context reads ${context.state} after the last resume()`
          );
          await harness.waitForMorePlayback('After the toggles');
          playback.stop();
          await AudioManager.setAudioSessionActivity(false);
        }
      );
    },
  },
  {
    title: 'Context Churn',
    run: async ({ harness, steps: { run } }) => {
      await run('Activate playback session', activatePlaybackSession);
      await run(
        `Open, play and close ${CONTEXT_CHURN_COUNT} contexts in turn`,
        async () => {
          for (let index = 1; index <= CONTEXT_CHURN_COUNT; index += 1) {
            await harness.playToneInNewContext(`Context ${index}`);
          }
        }
      );
      await run(
        `Play in ${PARALLEL_CONTEXT_COUNT} contexts at once`,
        async () => {
          // Not Promise.all: one failure would start the next scenario while
          // the other contexts are still open.
          const outcomes = await Promise.allSettled(
            Array.from({ length: PARALLEL_CONTEXT_COUNT }, (_, index) =>
              harness.playToneInNewContext(`Parallel context ${index + 1}`)
            )
          );
          const failure = outcomes.find(
            (outcome) => outcome.status === 'rejected'
          );
          if (failure) {
            throw failure.reason;
          }
        }
      );
      await run('A closed context refuses further calls', async () => {
        const context = new AudioContext();
        await context.close();
        check(
          context.state === 'closed',
          `The context reads ${context.state} after close()`
        );
        await rejectionOf(context.resume(), 'resume() of a closed context');
        await rejectionOf(context.suspend(), 'suspend() of a closed context');
        await rejectionOf(context.close(), 'close() of a closed context');
      });
      await run('The long-lived context still plays', async () => {
        const { assetBuffer } = harness.resources.getReadyResources();
        await harness.performCleanPlayback(assetBuffer, 1.4, 'After the churn');
      });
    },
  },
  {
    title: 'Output Stream Configurations',
    platform: 'android',
    run: async ({ harness, steps: { run } }) => {
      for (const androidOutputProfile of OUTPUT_PROFILES) {
        for (const latencyHint of LATENCY_HINTS) {
          const label = `${androidOutputProfile}, ${latencyHint}`;
          await run(`Play through a stream for ${label}`, () =>
            harness.playToneInNewContext(label, {
              androidOutputProfile,
              latencyHint,
            })
          );
        }
      }
    },
  },
];
