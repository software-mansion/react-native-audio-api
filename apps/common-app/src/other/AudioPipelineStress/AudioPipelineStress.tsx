import React, { FC, useEffect, useRef, useState } from 'react';
import { StyleSheet, View } from 'react-native';
import { AudioManager } from 'react-native-audio-api';

import { Button } from '../../components';
import * as TestUI from '../../testComponents';
import type {
  ControlAction,
  ScenarioItem,
  ScenarioStatus,
  StepItem,
} from '../../testComponents';
import { formatDurationMs, serializeUnknownError } from './helpers';
import { CATEGORIES, finalCheck } from './scenarios';
import StopRequestedError from './StopRequestedError';
import StressHarness from './StressHarness';
import StressResourceOwner from './StressResourceOwner';
import staticAsset from '../../examples/AudioPlayback/voice-sample-landing.mp3';
import type {
  RunnerState,
  ScenarioCategory,
  ScenarioSteps,
  StressScenario,
} from './types';

const READY_MESSAGE = 'Ready to run the audio pipeline stress suite.';

const FINAL_CHECK_LABEL = 'Final check';

/** The headings the results are listed under, in the order they run. */
const RESULT_GROUPS = [
  ...CATEGORIES.map(({ label }) => label),
  FINAL_CHECK_LABEL,
];

type StressResult = ScenarioItem & { group: string };

const AudioPipelineStress: FC = () => {
  const harnessRef = useRef(
    new StressHarness(new StressResourceOwner(staticAsset))
  );
  const {
    runnerState,
    setRunnerState,
    currentStep,
    showStep,
    liveLog,
    appendLog,
    clearLog,
  } = TestUI.useRunLog<RunnerState>('idle', READY_MESSAGE);
  const [results, setResults] = useState<StressResult[]>([]);

  useEffect(() => {
    const harness = harnessRef.current;

    return () => {
      harness.requestStop();
      harness.resources.cleanup().catch((error) => {
        console.warn('AudioPipelineStress cleanup failed', error);
      });
    };
  }, []);

  const isBusy = runnerState === 'running' || runnerState === 'stopping';

  const requestStop = () => {
    harnessRef.current.requestStop();
    setRunnerState((state) => (state === 'running' ? 'stopping' : state));
    appendLog('Stop requested.');
  };

  const runScenario = async (group: string, { title, run }: StressScenario) => {
    const harness = harnessRef.current;
    const startedAt = Date.now();
    const stepItems: StepItem[] = [];
    const addStep = (step: Omit<StepItem, 'id'>) => {
      stepItems.push({ id: String(stepItems.length), ...step });
    };
    const steps: ScenarioSteps = {
      run: async (message, stepAction) => {
        harness.ensureCanContinue();
        showStep(`${title}: ${message}`);
        appendLog(`[${title}] ${message}`);
        harness.takeKnownIssues();

        try {
          await stepAction();
          addStep({ message, status: 'pass' });
          harness.takeKnownIssues().forEach((details) => {
            addStep({
              message: 'Known issue RNAA-586: position events dropped',
              status: 'info',
              details,
            });
          });
        } catch (error) {
          const serializedError = serializeUnknownError(error, title);
          addStep({
            message,
            status: error instanceof StopRequestedError ? 'skipped' : 'fail',
            details: serializedError.details,
          });
          appendLog(`[${title}] ${serializedError.headline}`);
          throw error;
        }
      },
      info: (message, details) => addStep({ message, status: 'info', details }),
    };

    let status: ScenarioStatus = 'pass';
    appendLog(`Scenario start: ${title}`);

    try {
      await run({ harness, steps });
      appendLog(`Scenario pass: ${title}`);
    } catch (error) {
      if (error instanceof StopRequestedError) {
        status = 'skipped';
        appendLog(`Scenario skipped: ${title}`);
      } else {
        status = 'fail';
        const { headline, details } = serializeUnknownError(error, title);
        steps.info('Scenario failed', details);
        appendLog(`Scenario failed: ${headline}`);
      }
    }

    setResults((previous) => [
      ...previous,
      {
        id: `${title}-${startedAt}`,
        group,
        title,
        status,
        durationLabel: formatDurationMs(Date.now() - startedAt),
        steps: stepItems,
      },
    ]);

    if (status === 'fail') {
      await harness.hardReset(`${title} failed`);
    }

    if (status === 'skipped') {
      throw new StopRequestedError();
    }
  };

  const runCategories = async (categories: ScenarioCategory[]) => {
    if (isBusy) {
      return;
    }

    const harness = harnessRef.current;
    harness.beginRun(appendLog);
    setRunnerState('running');
    setResults([]);
    clearLog();
    showStep('Preparing audio pipeline resources...');

    try {
      const needsMicrophone = categories.some(
        (category) => category.needsMicrophone
      );
      if (needsMicrophone) {
        const permissionStatus =
          await AudioManager.requestRecordingPermissions();

        if (permissionStatus !== 'Granted') {
          throw new Error(
            `Microphone permission is required to run these scenarios (status=${permissionStatus})`
          );
        }
      }

      await harness.resources.recreate();

      for (const { label, scenarios } of categories) {
        for (const scenario of scenarios) {
          await runScenario(label, scenario);
        }
      }
      await runScenario(FINAL_CHECK_LABEL, finalCheck(needsMicrophone));

      appendLog('Suite completed.');
      showStep('Suite completed.');
    } catch (error) {
      if (error instanceof StopRequestedError) {
        appendLog('Suite stopped before completion.');
        showStep('Suite stopped.');
      } else {
        const serializedError = serializeUnknownError(error, 'Suite');
        appendLog(`Suite aborted: ${serializedError.headline}`);
        showStep(serializedError.headline);
      }
    } finally {
      await harness.resources.cleanup();
      setRunnerState('finished');
    }
  };

  const resetSuite = async () => {
    if (isBusy) {
      return;
    }

    showStep('Resetting resources...');
    setResults([]);
    clearLog();
    await harnessRef.current.resources.cleanup();
    showStep(READY_MESSAGE);
    setRunnerState('idle');
  };

  const countWithStatus = (status: ScenarioStatus) =>
    String(results.filter((result) => result.status === status).length);
  const controlActions: ControlAction[] = [
    {
      title: 'Stop',
      onPress: requestStop,
      disabled: runnerState !== 'running',
      minWidth: 90,
    },
    { title: 'Reset', onPress: resetSuite, disabled: isBusy, minWidth: 90 },
  ];

  return (
    <TestUI.TestLayout
      description="Automated playback and recording stress suite. Pick a category to run."
      summary={[
        { label: 'State', value: runnerState },
        { label: 'Passed', value: countWithStatus('pass') },
        { label: 'Failed', value: countWithStatus('fail') },
        { label: 'Skipped', value: countWithStatus('skipped') },
      ]}
      currentStep={currentStep}
      actions={controlActions}
    >
      <View style={styles.categories}>
        <Button
          testID="run-all"
          title="Run all"
          onPress={() => runCategories(CATEGORIES)}
          disabled={isBusy}
        />
        {CATEGORIES.map((category) => (
          <Button
            key={category.id}
            testID={`run-${category.id}`}
            title={category.label}
            onPress={() => runCategories([category])}
            disabled={isBusy}
          />
        ))}
      </View>
      {RESULT_GROUPS.map((group) => {
        const scenarios = results.filter((result) => result.group === group);
        return scenarios.length > 0 ? (
          <TestUI.ScenarioResults
            key={group}
            title={group}
            scenarios={scenarios}
            emptyMessage=""
          />
        ) : null;
      })}
      <TestUI.LiveLog
        entries={liveLog}
        emptyMessage="Live log will appear here while the suite runs."
      />
    </TestUI.TestLayout>
  );
};

export default AudioPipelineStress;

const styles = StyleSheet.create({
  categories: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    gap: 8,
  },
});
