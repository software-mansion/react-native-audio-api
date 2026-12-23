import { sleep } from '../sleep';
import { POSITION_POLL_INTERVAL_MS } from './constants';
import type { PlaybackProgressStats, SerializedError } from './types';

export function formatDurationMs(durationMs: number): string {
  return `${(durationMs / 1000).toFixed(2)}s`;
}

export function getPlaybackProgressThreshold(durationSeconds: number): number {
  return Number(
    Math.max(0.08, Math.min(durationSeconds * 0.15, 0.18)).toFixed(2)
  );
}

export function serializeUnknownError(
  error: unknown,
  contextLabel?: string
): SerializedError {
  const prefix = contextLabel ? `${contextLabel}: ` : '';

  if (error instanceof Error) {
    const headline = `${prefix}${error.name}: ${error.message}`;
    const details = [headline, error.stack].filter(Boolean).join('\n');

    return { headline, details };
  }

  const type = typeof error;
  const constructorName =
    error && typeof error === 'object' && 'constructor' in error
      ? ((error as { constructor?: { name?: string } }).constructor?.name ??
        'unknown')
      : 'n/a';
  const keys = error && typeof error === 'object' ? Object.keys(error) : [];

  let renderedValue = '';

  try {
    renderedValue =
      typeof error === 'string' ? error : JSON.stringify(error, null, 2);
  } catch {
    renderedValue = String(error);
  }

  const headline = `${prefix}Non-Error throw: ${String(error)}`;
  const details = [
    headline,
    `typeof=${type}`,
    `constructor=${constructorName}`,
    `keys=${keys.join(', ') || 'none'}`,
    `value=${renderedValue}`,
  ].join('\n');

  return { headline, details };
}

export function formatPlaybackProgressStats(
  stats: PlaybackProgressStats
): string {
  const diagnosis =
    stats.engineDeltaSeconds < 0.05
      ? 'engine-clock-stalled'
      : stats.positionMaxObservedSeconds < stats.thresholdSeconds
        ? 'engine-running-node-stalled'
        : 'engine-and-node-running';

  return [
    `diagnosis=${diagnosis}`,
    `threshold=${stats.thresholdSeconds.toFixed(2)}s`,
    `positionMax=${stats.positionMaxObservedSeconds.toFixed(3)}s`,
    `engineDelta=${stats.engineDeltaSeconds.toFixed(3)}s`,
    `engineStart=${stats.engineStartTimeSeconds.toFixed(3)}s`,
    `engineEnd=${stats.engineEndTimeSeconds.toFixed(3)}s`,
    `recentPositionSamples=[${stats.positionSamples
      .slice(-8)
      .map((value) => value.toFixed(3))
      .join(', ')}]`,
    `recentEngineSamples=[${stats.engineSamples
      .slice(-8)
      .map((value) => value.toFixed(3))
      .join(', ')}]`,
  ].join(', ');
}

/** Pass `failureMessage` as a function to report the state at the timeout. */
export async function waitForCondition(
  condition: () => boolean | Promise<boolean>,
  timeoutMs: number,
  failureMessage: string | (() => string),
  intervalMs: number = POSITION_POLL_INTERVAL_MS
): Promise<void> {
  const startedAt = Date.now();

  while (Date.now() - startedAt < timeoutMs) {
    if (await condition()) {
      return;
    }

    await sleep(intervalMs);
  }

  throw new Error(
    typeof failureMessage === 'string' ? failureMessage : failureMessage()
  );
}

export function check(condition: boolean, message: string): asserts condition {
  if (!condition) {
    throw new Error(message);
  }
}

export async function rejectionOf(
  promise: Promise<unknown>,
  call: string
): Promise<string> {
  try {
    await promise;
  } catch (error) {
    return error instanceof Error ? error.message : String(error);
  }
  throw new Error(`${call} resolved, but it should have been refused`);
}
