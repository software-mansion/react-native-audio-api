import { InvalidStateError } from '../../errors';
import { assertValidTime } from './time';

/** The rules of `start()` for every scheduled source, on native and web. */
export function assertCanStart(
  hasBeenStarted: boolean,
  when: number,
  offset: number = 0,
  duration: number = 0
): void {
  assertValidTime('when', when);
  assertValidTime('offset', offset);
  assertValidTime('duration', duration);
  if (hasBeenStarted) {
    throw new InvalidStateError('Cannot call start more than once');
  }
}

export function assertCanStop(hasBeenStarted: boolean, when: number): void {
  assertValidTime('when', when);
  if (!hasBeenStarted) {
    throw new InvalidStateError('Cannot call stop without calling start first');
  }
}

/** @param AudioBuffer - The class of the platform. */
export function assertCanSetBuffer(
  buffer: unknown,
  AudioBuffer: new (...args: never[]) => unknown,
  bufferHasBeenSet: boolean
): void {
  if (buffer === null) {
    return;
  }
  if (!(buffer instanceof AudioBuffer)) {
    throw new TypeError(
      'Failed to set buffer: the provided value is not of type AudioBuffer.'
    );
  }
  if (bufferHasBeenSet) {
    throw new InvalidStateError(
      'The buffer can only be set once and cannot be changed afterwards.'
    );
  }
}
