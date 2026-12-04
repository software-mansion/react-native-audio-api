import { useCallback, useEffect, useRef } from 'react';
import { AnimationCurve } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

const RISE_MS = 130;
const SETTLE_MS = 260;
const PEAK_SCALE = 1.06;

/**
 * A short scale bump on tap, run by the platform on the view that takes `ref`.
 * It transforms the orb's wrapper, never the views the orb's own motion
 * drives.
 */
export function useOrbTapAnimation() {
  const ref = useRef<ViewRef>(null);
  const settleTimer = useRef(0);

  const cancelSettle = useCallback(() => {
    if (settleTimer.current !== 0) {
      clearTimeout(settleTimer.current);
      settleTimer.current = 0;
    }
  }, []);
  useEffect(() => cancelSettle, [cancelSettle]);

  const pulse = useCallback(() => {
    const view = ref.current;
    if (!view) {
      return;
    }
    cancelSettle();
    view
      .animate(RISE_MS / 1000, AnimationCurve.EaseOut, () =>
        view.setScale(PEAK_SCALE, PEAK_SCALE, 1)
      )
      .startAnimation();
    settleTimer.current = setTimeout(() => {
      settleTimer.current = 0;
      view
        .animate(SETTLE_MS / 1000, AnimationCurve.EaseOut, () =>
          view.setScale(1, 1, 1)
        )
        .startAnimation();
    }, RISE_MS);
  }, [cancelSettle]);

  return { ref, pulse };
}
