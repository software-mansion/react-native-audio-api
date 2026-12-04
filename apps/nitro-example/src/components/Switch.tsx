import { useLayoutEffect, useRef } from 'react';
import { AnimationCurve, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { colors } from '../styles';
import { useTap } from '../ui/gestures';

interface SwitchProps {
  value: boolean;
  onValueChange: (value: boolean) => void;
}

const trackWidth = 51;
const trackHeight = 31;
const thumbSize = 27;
const thumbInset = (trackHeight - thumbSize) / 2;
const thumbTravel = trackWidth - thumbSize - thumbInset * 2;

/** An on/off toggle drawn from views: NitroUI has no native switch. */
function Switch({ value, onValueChange }: SwitchProps) {
  const thumb = useRef<ViewRef>(null);
  const isFirstLayout = useRef(true);
  const gestures = useTap(() => onValueChange(!value));

  useLayoutEffect(() => {
    const view = thumb.current;
    if (!view) return;
    const settle = () => view.setTranslation(value ? thumbTravel : 0, 0, 0);
    if (isFirstLayout.current) {
      isFirstLayout.current = false;
      settle();
    } else {
      view.animate(0.2, AnimationCurve.EaseInOut, settle).startAnimation();
    }
  }, [value]);

  return (
    <View
      gestureRecognizers={gestures}
      layout={{ width: trackWidth, height: trackHeight, padding: thumbInset }}
      style={{
        cornerRadius: trackHeight / 2,
        background: value ? colors.accent : colors.track,
      }}
    >
      <View
        ref={thumb}
        isUserInteractionEnabled={false}
        layout={{ width: thumbSize, height: thumbSize }}
        style={{ cornerRadius: thumbSize / 2, background: colors.textPrimary }}
      />
    </View>
  );
}

export default Switch;
