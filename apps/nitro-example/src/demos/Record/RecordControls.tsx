import { useLayoutEffect, useRef } from 'react';
import { AnimationCurve, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { RoundButton } from '../../components';
import { colors } from '../../styles';
import { Pressable } from '../../ui/Pressable';
import { RecordingState } from './types';

const sideButtonSize = 52;
const recordRingSize = 72;
const recordDotSize = 56;
const stopSquareSize = 28;
const stopSquareScale = stopSquareSize / recordDotSize;
/** The stop square's 7 pt corners, laid out before its scale. */
const stopSquareRadius = 7 / stopSquareScale;
const morphSeconds = 0.3;

interface RecordControlsProps {
  state: RecordingState;
  onRecordPress: () => void;
  onPausePress: () => void;
}

/**
 * Voice Memos style controls: the centre button records, and while a take is
 * running its red circle morphs into a stop square that ends and saves it.
 * Pause / Resume sits on the left; the right is left empty so the centre button
 * stays centred.
 */
function RecordControls({
  state,
  onRecordPress,
  onPausePress,
}: RecordControlsProps) {
  const isTakeRunning =
    state === RecordingState.Recording || state === RecordingState.Paused;
  const isBusy =
    state === RecordingState.Starting || state === RecordingState.Saving;

  const dot = useRef<ViewRef>(null);
  const isFirstLayout = useRef(true);

  useLayoutEffect(() => {
    const view = dot.current;
    if (!view) {
      return;
    }
    const settle = () => {
      const scale = isTakeRunning ? stopSquareScale : 1;
      view.setScale(scale, scale, 1);
      view.opacity = isBusy ? 0.4 : 1;
    };
    if (isFirstLayout.current) {
      isFirstLayout.current = false;
      settle();
    } else {
      view
        .animate(morphSeconds, AnimationCurve.EaseInOut, settle)
        .startAnimation();
    }
  }, [isTakeRunning, isBusy]);

  return (
    <View
      layout={{
        flexDirection: 'row',
        alignItems: 'center',
        justifyContent: 'center',
        gap: 26,
      }}
    >
      <View layout={{ width: sideButtonSize, height: sideButtonSize }}>
        {isTakeRunning && (
          <RoundButton
            variant="glass"
            iconColor={colors.textPrimary}
            icon={state === RecordingState.Paused ? 'play' : 'pause'}
            onPress={onPausePress}
            size={sideButtonSize}
            iconSize={22}
          />
        )}
      </View>

      <Pressable
        onPress={onRecordPress}
        disabled={isBusy}
        layout={{
          width: recordRingSize,
          height: recordRingSize,
          borderWidth: 4,
          alignItems: 'center',
          justifyContent: 'center',
        }}
        style={{
          cornerRadius: recordRingSize / 2,
          borderColor: colors.textPrimary,
        }}
      >
        <View
          ref={dot}
          isUserInteractionEnabled={false}
          layout={{ width: recordDotSize, height: recordDotSize }}
          style={{
            // The corners change at once; only the size and opacity are eased.
            cornerRadius: isTakeRunning ? stopSquareRadius : recordDotSize / 2,
            background: colors.accent,
          }}
        />
      </Pressable>

      <View layout={{ width: sideButtonSize, height: sideButtonSize }} />
    </View>
  );
}

export default RecordControls;
