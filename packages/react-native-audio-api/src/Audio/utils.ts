import AudioContext from '../core/AudioContext';
import { IndexSizeError } from '../errors';
import { audioAPIModule } from '../module';
import { AudioSource, AudioTagPlaybackState } from './types';

export function isPlaybackActive(state: AudioTagPlaybackState): boolean {
  return state === 'playing' || state === 'buffering';
}

/**
 * Rejects what the web `<audio>` element rejects for `volume`.
 *
 * @throws TypeError when `volume` is not finite, IndexSizeError when it is
 *   outside 0–1.
 */
export function assertValidVolume(volume: number): void {
  if (!Number.isFinite(volume)) {
    throw new TypeError('volume must be a finite number.');
  }
  if (volume < 0 || volume > 1) {
    throw new IndexSizeError(
      `The volume provided (${volume}) is outside the range [0, 1].`
    );
  }
}

/**
 * Checks a seek target and moves it into the track, as the web `<audio>`
 * element does for `currentTime`, instead of rejecting it.
 *
 * @param duration - Track length in seconds; zero or less when unknown, which
 *   leaves the target without an upper bound.
 * @throws TypeError when `seconds` is not finite.
 */
export function clampToTrack(seconds: number, duration: number): number {
  if (!Number.isFinite(seconds)) {
    throw new TypeError('seekToTime must be a finite number.');
  }
  return Math.min(Math.max(0, seconds), duration > 0 ? duration : Infinity);
}

/** The context of the tags given none, and how many tags hold it. */
let shared: { context: AudioContext; holders: number } | undefined;

/** Holds the shared context, starting a new one when none is open. */
export function acquireSharedContext(): AudioContext {
  shared ??= { context: new AudioContext(), holders: 0 };
  shared.holders += 1;
  return shared.context;
}

/** The last holder to let go closes it. */
export function releaseSharedContext(context: AudioContext): void {
  if (shared?.context !== context || --shared.holders > 0) {
    return;
  }
  shared = undefined;
  context.close().catch(() => {});
}

export function resolveSourcePath(source: AudioSource): string {
  if (typeof source === 'string') {
    return source;
  }

  if (typeof source === 'number') {
    return audioAPIModule().resolveAssetUri(source) ?? '';
  }

  return source.uri ?? '';
}

export function getSourceHeaders(
  source: AudioSource
): Record<string, string> | undefined {
  return typeof source === 'object' ? source.headers : undefined;
}
