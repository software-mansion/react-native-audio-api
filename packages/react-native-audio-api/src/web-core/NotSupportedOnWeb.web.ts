import { NotSupportedError } from '../errors';
import type { OnInterruptionEventType } from '../events/types';

// Native-only classes, exported on web so shared code imports the same names on every
// platform and fails with a clear error where it would otherwise get `undefined`.

export function notSupportedOnWeb(name: string): NotSupportedError {
  return new NotSupportedError(`${name} is not supported on web.`);
}

export class AudioRecorder {
  constructor() {
    throw notSupportedOnWeb('AudioRecorder');
  }

  // Nothing records on web, so these have a truthful answer, or nothing to do.
  static isRecordingOngoing(): boolean {
    return false;
  }

  static isRecordingInterrupted(): boolean {
    return false;
  }

  static observeRecordingInterruptions(
    _callback: ((event: OnInterruptionEventType) => void) | null
  ): void {}

  static consumeLastRecordingResult(): null {
    return null;
  }
}

export class AudioConsumer {
  constructor() {
    throw notSupportedOnWeb('AudioConsumer');
  }
}

export class AudioBufferQueueSourceNode {
  constructor() {
    throw notSupportedOnWeb('AudioBufferQueueSourceNode');
  }
}
