import { useCallback, useState } from 'react';

import FallingNotes from './FallingNotes';
import type { KeyboardScroll } from './keyboardScroll';
import { scoreStartDelay, type ScoreNote } from './usePianoDevApi';
import { useKeyboardFollow } from './useKeyboardFollow';

/**
 * Score time in seconds, counted from mount. The score's first note sounds
 * `scoreStartDelay` after `play()`, so the clock starts that far below zero.
 */
function useScoreClock() {
  const [startedAt] = useState(
    () => performance.now() / 1000 + scoreStartDelay
  );
  return useCallback(() => performance.now() / 1000 - startedAt, [startedAt]);
}

interface ScorePlaybackProps {
  score: ScoreNote[];
  scroll: KeyboardScroll;
  viewportWidth: number;
}

/**
 * Shown while the app plays a score on its own: notes fall onto the keys and
 * the keyboard slides to keep the melody on screen.
 */
function ScorePlayback({ score, scroll, viewportWidth }: ScorePlaybackProps) {
  const elapsed = useScoreClock();
  useKeyboardFollow({ score, elapsed, scroll, viewportWidth });

  return <FallingNotes score={score} elapsed={elapsed} scroll={scroll} />;
}

export default ScorePlayback;
