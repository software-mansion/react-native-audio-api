import { RangeError } from '../../errors';

/** What WebIDL and the spec demand of `when`, `offset` and `duration`. */
export function assertValidTime(name: string, value: number): void {
  if (!Number.isFinite(value)) {
    throw new TypeError(`${name} must be a finite number: ${value}`);
  }
  if (value < 0) {
    throw new RangeError(
      `${name} must be a finite non-negative number: ${value}`
    );
  }
}
