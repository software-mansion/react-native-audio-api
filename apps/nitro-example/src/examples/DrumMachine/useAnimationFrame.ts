import { useEffect } from 'react';

import { useLatest } from '../../ui/gestures';

/** Calls the latest `onFrame` once per display frame while `isActive`. */
export function useAnimationFrame(onFrame: () => void, isActive = true) {
  const latest = useLatest(onFrame);

  useEffect(() => {
    if (!isActive) {
      return;
    }

    let frame = requestAnimationFrame(function loop() {
      latest.current();
      frame = requestAnimationFrame(loop);
    });

    return () => cancelAnimationFrame(frame);
  }, [isActive, latest]);
}
