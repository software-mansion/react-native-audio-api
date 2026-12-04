import { useEffect, useRef, useState } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { colors } from '../styles';
import { usePan } from '../ui/gestures';

// A classic knob sweeps 270° starting at the 7 o'clock position.
const sweepDegrees = 270;
const ringWidth = 5;
// Points of vertical drag that move the knob through its full range.
const dragRange = 160;

interface KnobProps {
  label: string;
  /** Normalised 0..1 position. */
  value: number;
  onValueChange: (value: number) => void;
  color?: string;
  size?: number;
  formatValue?: (value: number) => string;
}

const defaultFormatValue = (value: number) =>
  Math.round(value * 100).toString();

const clamp01 = (value: number) => Math.min(1, Math.max(0, value));

/**
 * A rotary control driven by a vertical drag: a ring holding a face whose
 * pointer turns with the value. It ignores `value` changes while dragging,
 * which echo the gesture a few frames late.
 */
function Knob({
  label,
  value,
  onValueChange,
  color = colors.accent,
  size = 64,
  formatValue = defaultFormatValue,
}: KnobProps) {
  const [progress, setProgress] = useState(value);
  const dragStartValue = useRef(value);
  const isDragging = useRef(false);

  useEffect(() => {
    if (!isDragging.current) {
      setProgress(value);
    }
  }, [value]);

  const gestures = usePan({
    onBegin: () => {
      isDragging.current = true;
      dragStartValue.current = progress;
    },
    onChange: ({ translationY }) => {
      const next = clamp01(dragStartValue.current - translationY / dragRange);
      setProgress(next);
      onValueChange(next);
    },
    onEnd: () => {
      isDragging.current = false;
    },
  });

  const faceSize = size - ringWidth * 2 - 8;
  const pointerLength = faceSize * 0.3;

  return (
    <View layout={{ alignItems: 'center', gap: 6 }}>
      <View
        gestureRecognizers={gestures}
        layout={{
          width: size,
          height: size,
          alignItems: 'center',
          justifyContent: 'center',
          borderWidth: ringWidth,
        }}
        style={{ cornerRadius: size / 2, borderColor: colors.track }}
      >
        <View
          isUserInteractionEnabled={false}
          layout={{ width: faceSize, height: faceSize, alignItems: 'center' }}
          style={{
            cornerRadius: faceSize / 2,
            background: colors.surfacePressed,
            rotate: (progress - 0.5) * sweepDegrees,
          }}
        >
          <View
            layout={{ width: 3, height: pointerLength, marginTop: 4 }}
            style={{ cornerRadius: 1.5, background: color }}
          />
        </View>
      </View>
      <Text fontSize={13} fontWeight="semibold" color={colors.textPrimary}>
        {formatValue(progress)}
      </Text>
      <Text fontSize={11} fontWeight="bold" color={colors.textMuted}>
        {label.toUpperCase()}
      </Text>
    </View>
  );
}

export default Knob;
