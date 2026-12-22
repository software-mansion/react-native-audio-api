import { Platform } from 'react-native';
import { AudioManager } from 'react-native-audio-api';
import type { AudioFocusType, IOSMode } from 'react-native-audio-api';

import { describeError } from '../../AudioIOPlayground/log';
import {
  activatePlaybackSession,
  activateRecordingSession,
} from '../audioSessions';
import { LONG_PLAYBACK_SECONDS } from '../constants';
import {
  formatPlaybackProgressStats,
  getPlaybackProgressThreshold,
  rejectionOf,
  waitForCondition,
} from '../helpers';
import type { StressScenario } from '../types';

const RECORDING_MODES: IOSMode[] = [
  'measurement',
  'spokenAudio',
  'videoRecording',
];

const FOCUS_TYPES: AudioFocusType[] = [
  'gain',
  'gainTransient',
  'gainTransientExclusive',
  'gainTransientMayDuck',
];

/** Communication sessions and devices need Android 12. */
const COMMUNICATION_SESSION_API_LEVEL = 31;
const COMMUNICATION_ROUTE_TIMEOUT_MS = 3000;

/** AVAudioSession on iOS; audio focus and the communication session on Android. */
export const sessionScenarios: StressScenario[] = [
  {
    title: 'Playback Session Deactivation Mid Run',
    platform: 'ios',
    run: async ({ harness, steps: { run, info } }) => {
      await run('Start playback and wait for initial progress', async () => {
        const { assetBuffer, playback } = harness.resources.getReadyResources();
        await activatePlaybackSession();
        await playback.play(assetBuffer, 2.2);
        const playbackStats = await harness.waitForPlaybackProgress(
          getPlaybackProgressThreshold(2.2),
          'Playback Session Deactivation Mid Run'
        );
        info(
          'Playback engine timing before session deactivation',
          formatPlaybackProgressStats(playbackStats)
        );
      });
      await run(
        'Deactivate session without pausing playback first',
        async () => {
          await AudioManager.setAudioSessionActivity(false);
          await harness.waitForPlaybackToStall();
        }
      );
      await run(
        'Reactivate playback and confirm fresh playback still works',
        async () => {
          const { assetBuffer, playback } =
            harness.resources.getReadyResources();
          playback.stop();
          const playbackStats = await harness.performCleanPlayback(
            assetBuffer,
            1.2,
            'Playback Session Deactivation Recovery'
          );
          info(
            'Playback engine timing after recovery',
            formatPlaybackProgressStats(playbackStats)
          );
        }
      );
    },
  },
  {
    title: 'Record Session Deactivation Mid Run',
    platform: 'ios',
    run: async ({ harness, steps: { run, info } }) => {
      const { resources } = harness;
      await run('Start recording and wait for callback data', async () => {
        await activateRecordingSession();
        resources.configureRecorderTap();
        await resources.startRecording();
        await harness.waitForMoreRecordingCallbacks(1);
      });
      await run(
        'Deactivate session without stopping recording first',
        async () => {
          await AudioManager.setAudioSessionActivity(false);
          await harness.waitForRecordingToStall();
          info(
            'Recorder paused state after session deactivation',
            `isPaused=${resources.recorder?.isPaused() ?? false}`
          );
        }
      );
      await run(
        'Attempt stop after deactivation, then recreate resources',
        async () => {
          const { recorder } = resources.getReadyResources();

          try {
            await recorder.stop();
          } catch (error) {
            info(
              'Recorder stop rejected after deactivation',
              describeError(error)
            );
          } finally {
            recorder.clearOnAudioReady();
          }

          await harness.hardReset('recover after recording deactivation');
        }
      );
      await run('Run one clean record and decode cycle after recovery', () =>
        harness.performCleanRecording()
      );
    },
  },
  {
    title: 'Wrong Category Then Recover',
    platform: 'ios',
    run: async ({ harness, steps: { run, info } }) => {
      const { resources } = harness;
      await run(
        'Attempt recording while the session is configured for playback',
        async () => {
          await activatePlaybackSession();
          resources.configureRecorderTap();

          let startError: unknown;
          try {
            await resources.startRecording();
          } catch (error) {
            startError = error;
          }

          if (startError === undefined) {
            // Where the default output device also has input channels, as on
            // Argent Cloud's hosts, iOS gives a playback session an input. The
            // route doesn't list it, so only arriving audio proves it.
            await harness.waitForMoreRecordingCallbacks(1);
            await resources.recorder?.stop();
            info('The playback session has an input, so nothing was rejected');
          } else {
            info(
              'Recorder rejected the wrong category as expected',
              describeError(startError)
            );
          }

          resources.recorder?.clearOnAudioReady();
          await AudioManager.setAudioSessionActivity(false);
        }
      );
      await run(
        'Switch back to playAndRecord and confirm clean recording works',
        () => harness.performCleanRecording()
      );
    },
  },
  {
    title: 'Category Switch During Playback',
    platform: 'ios',
    run: async ({ harness, steps: { run } }) => {
      await run(
        'Switch to playAndRecord and back while the asset plays',
        async () => {
          const { assetBuffer, playback } =
            harness.resources.getReadyResources();
          await activatePlaybackSession();
          await playback.play(assetBuffer, LONG_PLAYBACK_SECONDS);
          await harness.waitForMorePlayback('In playback');

          await activateRecordingSession();
          await harness.waitForMorePlayback('Switched to playAndRecord');

          await activatePlaybackSession();
          await harness.waitForMorePlayback('Switched back to playback');

          playback.stop();
          await AudioManager.setAudioSessionActivity(false);
        }
      );
    },
  },
  {
    title: 'Session Modes',
    platform: 'ios',
    run: async ({ harness, steps: { run } }) => {
      for (const mode of RECORDING_MODES) {
        await run(`Record in ${mode} mode`, () =>
          harness.performCleanRecording(mode)
        );
      }
    },
  },
  {
    title: 'Playback Outlives Session Deactivation',
    platform: 'android',
    run: async ({ harness, steps: { run } }) => {
      // Unlike iOS, where deactivating the session stops the engine.
      await run('Deactivate the session while the asset plays', async () => {
        const { assetBuffer, playback } = harness.resources.getReadyResources();
        await playback.play(assetBuffer, LONG_PLAYBACK_SECONDS);
        await harness.waitForMorePlayback('Before deactivation');
        await AudioManager.setAudioSessionActivity(false);
        await harness.waitForMorePlayback('After deactivation');
        playback.stop();
      });
    },
  },
  {
    title: 'Audio Focus Churn',
    platform: 'android',
    run: async ({ harness, steps: { run } }) => {
      await run('Request every focus type while the asset plays', async () => {
        const { assetBuffer, playback } = harness.resources.getReadyResources();
        await playback.play(assetBuffer, LONG_PLAYBACK_SECONDS);
        try {
          for (const focusType of FOCUS_TYPES) {
            AudioManager.observeAudioInterruptions(focusType);
            await harness.waitForMorePlayback(`Focus ${focusType}`);
          }
        } finally {
          AudioManager.observeAudioInterruptions(false);
        }
        await harness.waitForMorePlayback('Focus abandoned');
        playback.stop();
      });
    },
  },
  {
    title: 'Communication Session',
    platform: 'android',
    run: async ({ harness, steps: { run, info } }) => {
      const activate = () => {
        AudioManager.setSystemOptions({ android: { mode: 'inCommunication' } });
        return AudioManager.setAudioSessionActivity(true);
      };
      const deactivate = () => {
        AudioManager.setSystemOptions({});
        return AudioManager.setAudioSessionActivity(false);
      };

      try {
        if (Number(Platform.Version) < COMMUNICATION_SESSION_API_LEVEL) {
          await run('Refused below Android 12', async () => {
            info(
              'Refusal',
              await rejectionOf(activate(), 'A communication session')
            );
          });
          return;
        }

        await run('Activate the session', activate);
        await run('Record over playback inside the session', () =>
          harness.performFullDuplex('Communication Session')
        );
        await run('Route to the speaker and back', async () => {
          await AudioManager.setCommunicationDevice('speaker');
          // Android accepts the request before the route moves.
          let category: string | undefined;
          await waitForCondition(
            async () => {
              const device = await AudioManager.getCommunicationDevice();
              category = device?.category;
              return category === 'Built-in Speaker';
            },
            COMMUNICATION_ROUTE_TIMEOUT_MS,
            () => `The communication device is ${category ?? 'not set'}`
          );
          await AudioManager.setCommunicationDevice('systemDefault');
        });
      } finally {
        await deactivate();
      }

      await run('Record and play once the session is over', async () => {
        const capture = await harness.performCleanRecording();
        await harness.performCleanPlayback(
          capture.decodedBuffer,
          1.4,
          'After the communication session'
        );
      });
    },
  },
];
