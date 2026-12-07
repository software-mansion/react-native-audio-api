import { NotSupportedError } from '../errors';

// Native-only classes, exported on web so shared code imports the same names on every
// platform and fails with a clear error where it would otherwise get `undefined`.

export function notSupportedOnWeb(name: string): NotSupportedError {
  return new NotSupportedError(`${name} is not supported on web.`);
}

export class AudioRecorder {
  constructor() {
    throw notSupportedOnWeb('AudioRecorder');
  }

  // Nothing records on web, so these queries have a truthful answer.
  static isRecordingOngoing(): boolean {
    return false;
  }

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
