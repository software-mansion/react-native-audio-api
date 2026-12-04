import { useRef } from 'react';
import type { ComponentProps } from 'react';
import { AnimationCurve, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { useTap } from './gestures';

type ViewProps = ComponentProps<typeof View>;

interface PressableProps extends Omit<ViewProps, 'gestureRecognizers'> {
  onPress: () => void;
  disabled?: boolean;
}

const flashOpacity = 0.55;
const flashSeconds = 0.25;

/**
 * A view that acts on a tap and dims for a moment to confirm it. A tap
 * recognizer reports only the release, so there is no held-down state; it
 * leaves scrolling to an enclosing scroll view.
 */
export function Pressable({ onPress, disabled = false, ...props }: PressableProps) {
  const ref = useRef<ViewRef>(null);

  const gestures = useTap(() => {
    const view = ref.current;
    if (view) {
      view.opacity = flashOpacity;
      view
        .animate(flashSeconds, AnimationCurve.EaseOut, () => {
          view.opacity = 1;
        })
        .startAnimation();
    }
    onPress();
  }, !disabled);

  return <View ref={ref} gestureRecognizers={gestures} {...props} />;
}
