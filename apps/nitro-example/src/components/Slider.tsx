import { useEffect, useRef, useState } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { colors } from '../styles';
import { usePan } from '../ui/gestures';

interface SliderProps {
  min: number;
  max: number;
  step: number;

  value: number;
  label?: string;
  /**
   * `logarithmic` spreads a wide range evenly by ratio (each doubling covers
   * the same track distance). Requires `min > 0`.
   */
  scale?: SliderScale;
  /** Called once the drag ends, with the value rounded to `step`. */
  onValueChange: (value: number) => void;
}

type SliderScale = 'linear' | 'logarithmic';

const trackHeight = 4;
const thumbSize = 24;
const touchHeight = 40;

const clamp01 = (value: number) => Math.min(1, Math.max(0, value));

function roundToStep(value: number, step: number): number {
  return Math.round(value / step) * step;
}

function formatSliderValue(value: number, step: number): string {
  const rounded = roundToStep(value, step);
  return step < 1 ? rounded.toFixed(2) : String(rounded);
}

/**
 * A slider drawn from views (NitroUI has no native one) under a row holding
 * the label and the live value. Drag anywhere along it: the thumb moves by the
 * drag distance, because a NitroUI pan reports no touch position.
 */
function Slider({
  value,
  onValueChange,
  min,
  max,
  step,
  label,
  scale = 'linear',
}: SliderProps) {
  const isLogarithmic = scale === 'logarithmic';

  const toProgress = (current: number) =>
    clamp01(
      isLogarithmic
        ? Math.log(current / min) / Math.log(max / min)
        : (current - min) / (max - min)
    );
  const toValue = (progress: number) =>
    isLogarithmic
      ? min * Math.pow(max / min, progress)
      : min + (max - min) * progress;

  const [progress, setProgress] = useState(() => toProgress(value));
  const dragStartProgress = useRef(0);
  const liveProgress = useRef(progress);

  useEffect(() => {
    setProgress(toProgress(value));
    // Only an outside change of `value` moves the thumb.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [value, min, max, scale]);

  const gestures = usePan({
    onBegin: () => {
      dragStartProgress.current = progress;
      liveProgress.current = progress;
    },
    onChange: ({ translationX, view }) => {
      const trackWidth = view.getFrame().width - thumbSize;
      if (trackWidth <= 0) return;
      liveProgress.current = clamp01(
        dragStartProgress.current + translationX / trackWidth
      );
      setProgress(liveProgress.current);
    },
    onEnd: () =>
      onValueChange(roundToStep(toValue(liveProgress.current), step)),
  });

  return (
    <View layout={{ alignSelf: 'stretch' }}>
      <View
        layout={{
          flexDirection: 'row',
          justifyContent: 'space-between',
          marginHorizontal: 4,
        }}
      >
        {label ? (
          <Text fontSize={15} color={colors.textSecondary}>
            {label}
          </Text>
        ) : (
          <View />
        )}
        <Text fontSize={15} fontWeight="semibold" color={colors.textPrimary}>
          {formatSliderValue(toValue(progress), step)}
        </Text>
      </View>
      <View
        gestureRecognizers={gestures}
        layout={{
          height: touchHeight,
          justifyContent: 'center',
          paddingHorizontal: thumbSize / 2,
        }}
      >
        <View
          isUserInteractionEnabled={false}
          layout={{ height: trackHeight }}
          style={{ cornerRadius: trackHeight / 2, background: colors.track }}
        >
          <View
            layout={{ height: trackHeight, width: `${progress * 100}%` }}
            style={{ cornerRadius: trackHeight / 2, background: colors.accent }}
          />
          <View
            layout={{
              position: 'absolute',
              left: `${progress * 100}%`,
              top: (trackHeight - thumbSize) / 2,
              marginLeft: -thumbSize / 2,
              width: thumbSize,
              height: thumbSize,
            }}
            style={{
              cornerRadius: thumbSize / 2,
              background: colors.textPrimary,
            }}
          />
        </View>
      </View>
    </View>
  );
}

export default Slider;
