import { Platform } from 'react-native';

import type { ScenarioCategory } from '../types';
import { fileScenarios } from './files';
import { playAndRecordScenarios } from './playAndRecord';
import { playbackScenarios } from './playback';
import { recordingScenarios } from './recording';
import { sessionScenarios } from './session';

export { finalCheck } from './finalCheck';

const ALL_CATEGORIES: ScenarioCategory[] = [
  {
    id: 'playback',
    label: 'Playback',
    needsMicrophone: false,
    scenarios: playbackScenarios,
  },
  {
    id: 'recording',
    label: 'Recording',
    needsMicrophone: true,
    scenarios: recordingScenarios,
  },
  {
    id: 'play-and-record',
    label: 'Play + record',
    needsMicrophone: true,
    scenarios: playAndRecordScenarios,
  },
  {
    id: 'session',
    label: 'Session',
    needsMicrophone: true,
    scenarios: sessionScenarios,
  },
  {
    id: 'files',
    label: 'Files',
    needsMicrophone: true,
    scenarios: fileScenarios,
  },
];

/** The categories, without the scenarios of the other platform. */
export const CATEGORIES = ALL_CATEGORIES.map((category) => ({
  ...category,
  scenarios: category.scenarios.filter(
    ({ platform }) => platform === undefined || platform === Platform.OS
  ),
}));
