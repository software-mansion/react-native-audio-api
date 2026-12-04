import { useRef, useState } from 'react';
import type { ComponentProps } from 'react';
import { View } from 'nitro-ui-renderer';

import { colors } from '../styles';
import { usePan } from '../ui/gestures';

interface ProgressBarProps {
  /** 0..1; values outside are clamped. */
  progress: number;
  color?: string;
  height?: number;
  layout?: ComponentProps<typeof View>['layout'];
  /**
   * Makes the bar seekable: drag along it, and this is called with the chosen
   * progress (0..1) when the finger lifts.
   */
  onSeek?: (progress: number) => void;
  /** While seeking, the progress under the thumb; `null` once the finger lifts. */
  onScrub?: (progress: number | null) => void;
}

const thumbSize = 12;
/** Extra touch room above and below a seekable bar (pt). */
const touchMargin = 12;

const clamp01 = (value: number) => Math.min(1, Math.max(0, value));

/**
 * A thin track with a filled share, for playback position and levels. With
 * `onSeek` it gains a thumb that moves by the drag distance (a NitroUI pan
 * reports no touch position, so a tap cannot jump to a point).
 */
function ProgressBar({
  progress,
  color = colors.accent,
  height = 4,
  layout,
  onSeek,
  onScrub,
}: ProgressBarProps) {
  const [scrubProgress, setScrubProgress] = useState<number | null>(null);
  const dragStartProgress = useRef(0);
  const liveProgress = useRef(0);
  const isSeekable = onSeek !== undefined;

  const gestures = usePan(
    {
      onBegin: () => {
        dragStartProgress.current = clamp01(progress);
        liveProgress.current = dragStartProgress.current;
      },
      onChange: ({ translationX, view }) => {
        const { width } = view.getFrame();
        if (width <= 0) return;
        liveProgress.current = clamp01(
          dragStartProgress.current + translationX / width
        );
        setScrubProgress(liveProgress.current);
        onScrub?.(liveProgress.current);
      },
      onEnd: () => {
        setScrubProgress(null);
        onScrub?.(null);
        onSeek?.(liveProgress.current);
      },
    },
    isSeekable
  );

  const shown = `${clamp01(scrubProgress ?? progress) * 100}%` as const;

  return (
    <View
      gestureRecognizers={isSeekable ? gestures : undefined}
      layout={{
        alignSelf: 'stretch',
        justifyContent: 'center',
        paddingVertical: isSeekable ? touchMargin : 0,
        ...layout,
      }}
    >
      <View
        isUserInteractionEnabled={false}
        layout={{ height }}
        style={{ cornerRadius: height / 2, background: colors.track }}
      >
        <View
          layout={{ height, width: shown }}
          style={{ cornerRadius: height / 2, background: color }}
        />
        {isSeekable && (
          <View
            layout={{
              position: 'absolute',
              left: shown,
              top: (height - thumbSize) / 2,
              marginLeft: -thumbSize / 2,
              width: thumbSize,
              height: thumbSize,
            }}
            style={{ cornerRadius: thumbSize / 2, background: color }}
          />
        )}
      </View>
    </View>
  );
}

export default ProgressBar;
