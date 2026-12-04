import { useEffect, useMemo } from 'react';

import { buildFollowTrack, followSampleInterval } from './followTrack';
import type { KeyboardScroll } from './keyboardScroll';
import type { ScoreNote } from './usePianoDevApi';

/** Seconds the keyboard takes to cover about two thirds of a move. */
const glideTime = 0.3;

interface KeyboardFollowOptions {
  score: ScoreNote[];
  /** Score time in seconds, negative before the first note. */
  elapsed: () => number;
  scroll: KeyboardScroll;
  viewportWidth: number;
}

/**
 * Slides the keyboard along with a playing score, so the keys carrying the
 * melody stay on screen (see `buildFollowTrack`). Eases toward each new
 * position every frame instead of jumping.
 */
export function useKeyboardFollow({
  score,
  elapsed,
  scroll,
  viewportWidth,
}: KeyboardFollowOptions) {
  const track = useMemo(
    () => buildFollowTrack(score, viewportWidth),
    [score, viewportWidth]
  );

  useEffect(() => {
    if (track.length === 0) {
      return;
    }

    let frame = 0;
    let position: number | null = null;
    let previousTimestamp: number | null = null;

    const follow = (timestamp: number) => {
      const sample = Math.min(
        track.length - 1,
        Math.max(0, elapsed() / followSampleInterval)
      );
      const before = Math.floor(sample);
      const after = Math.min(track.length - 1, before + 1);
      const target =
        track[before] + (track[after] - track[before]) * (sample - before);

      const current: number = position ?? scroll.offset;
      const frameSeconds =
        (previousTimestamp === null ? 16 : timestamp - previousTimestamp) /
        1000;
      previousTimestamp = timestamp;
      const next =
        current +
        (target - current) * (1 - Math.exp(-frameSeconds / glideTime));
      position = next;

      if (Math.abs(next - scroll.offset) > 0.5) {
        scroll.jumpTo(next);
      }
      frame = requestAnimationFrame(follow);
    };
    frame = requestAnimationFrame(follow);

    return () => cancelAnimationFrame(frame);
  }, [track, elapsed, scroll]);
}
