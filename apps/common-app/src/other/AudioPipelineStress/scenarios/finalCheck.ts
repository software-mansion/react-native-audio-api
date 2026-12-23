import type { StressScenario } from '../types';

/**
 * Ends every run: whatever ran before, the pipeline still works. Only plays
 * when the run had no use for the microphone.
 */
export function finalCheck(needsMicrophone: boolean): StressScenario {
  return {
    title: 'Final Clean Cycle',
    run: async ({ harness, steps: { run } }) => {
      if (needsMicrophone) {
        await run('Run one final clean record and playback cycle', async () => {
          const capture = await harness.performCleanRecording();
          await harness.performCleanPlayback(
            capture.decodedBuffer,
            1.4,
            'Final Clean Cycle: playback after recording'
          );
        });
        return;
      }

      await run('Run one final clean playback cycle', async () => {
        const { assetBuffer } = harness.resources.getReadyResources();
        await harness.performCleanPlayback(
          assetBuffer,
          1.4,
          'Final Clean Cycle: playback'
        );
      });
    },
  };
}
