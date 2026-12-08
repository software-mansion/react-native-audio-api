import { useEffect, useRef } from 'react';
import { AnimationCurve, View } from 'nitro-ui-renderer';
import type { ColorValue, ViewRef } from 'nitro-ui-renderer';

interface SpinnerProps {
  color: ColorValue;
  size?: number;
}

const stepDegrees = 120;
const stepSeconds = 0.3;

/** An indeterminate progress indicator: a dot circling a ring. */
function Spinner({ color, size = 20 }: SpinnerProps) {
  const ring = useRef<ViewRef>(null);
  const dotSize = size * 0.3;

  useEffect(() => {
    let degrees = 0;
    // Steps under 180°: the platform turns along the shorter direction.
    const turn = () => {
      const view = ring.current;
      if (!view) return;
      degrees += stepDegrees;
      view
        .animate(stepSeconds, AnimationCurve.Linear, () =>
          view.setRotation(degrees)
        )
        .startAnimation();
    };
    turn();
    const timer = setInterval(turn, stepSeconds * 1000);
    return () => clearInterval(timer);
  }, []);

  return (
    <View
      ref={ring}
      isUserInteractionEnabled={false}
      layout={{ width: size, height: size, alignItems: 'center' }}
    >
      <View
        layout={{ width: dotSize, height: dotSize }}
        style={{ cornerRadius: dotSize / 2, background: color }}
      />
    </View>
  );
}

export default Spinner;
