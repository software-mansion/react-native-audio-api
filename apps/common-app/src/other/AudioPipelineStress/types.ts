import type {
  AudioBuffer,
  AudioContext,
  AudioRecorder,
} from 'react-native-audio-api';

import type StressHarness from './StressHarness';
import type StressPlaybackController from './StressPlaybackController';

export type RunnerState = 'idle' | 'running' | 'stopping' | 'finished';

export interface ScenarioSteps {
  /** Runs one step; a failure is recorded and aborts the scenario. */
  run: (message: string, action: () => Promise<unknown>) => Promise<void>;
  /** Records diagnostics that are neither a pass nor a failure. */
  info: (message: string, details?: string) => void;
}

export interface ScenarioEnv {
  harness: StressHarness;
  steps: ScenarioSteps;
}

export interface StressScenario {
  title: string;
  /** The only platform the scenario runs on; every platform when left out. */
  platform?: 'ios' | 'android';
  run: (env: ScenarioEnv) => Promise<void>;
}

export interface ScenarioCategory {
  /** Names the category's run button: testID `run-<id>`. */
  id: string;
  label: string;
  needsMicrophone: boolean;
  scenarios: StressScenario[];
}

export interface RecordingCapture {
  decodedBuffer: AudioBuffer;
  fileDurationSeconds: number;
  path: string;
}

export interface ReadyResources {
  assetBuffer: AudioBuffer;
  context: AudioContext;
  playback: StressPlaybackController;
  recorder: AudioRecorder;
}

export interface SerializedError {
  headline: string;
  details: string;
}

export interface PlaybackProgressStats {
  engineEndTimeSeconds: number;
  engineDeltaSeconds: number;
  engineStartTimeSeconds: number;
  engineSamples: number[];
  positionMaxObservedSeconds: number;
  positionSamples: number[];
  thresholdSeconds: number;
}
