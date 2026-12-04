import { useLayoutEffect, useRef } from 'react';
import type { PropsWithChildren } from 'react';
import { useSafeAreaInsets, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { layout } from '../styles';
import GlassSurface from './GlassSurface';

const sideGap = 8;
const bottomGap = 8;

type ControlsSheetProps = PropsWithChildren<{
  /**
   * Space the card and its gap cover above the bottom safe area (which
   * `Container` already keeps clear), so content can pad itself clear of it.
   */
  onCoveredHeightChange?: (height: number) => void;
}>;

/**
 * A screen's always-visible controls: a liquid glass card floating above the home
 * indicator, sized to its content. Render it last inside a full-screen view
 * that has no padding of its own (such as a `Container` with
 * `disablePadding`); it overlays that view.
 */
function ControlsSheet({ onCoveredHeightChange, children }: ControlsSheetProps) {
  const insets = useSafeAreaInsets();
  const card = useRef<ViewRef>(null);
  const reportedHeight = useRef(-1);

  // After every commit: the card's height follows its children.
  useLayoutEffect(() => {
    const frame = requestAnimationFrame(() => {
      const height = (card.current?.getFrame().height ?? 0) + bottomGap;
      if (height !== reportedHeight.current) {
        reportedHeight.current = height;
        onCoveredHeightChange?.(height);
      }
    });
    return () => cancelAnimationFrame(frame);
  });

  return (
    <View
      ref={card}
      layout={{
        position: 'absolute',
        left: sideGap,
        right: sideGap,
        bottom: insets.bottom + bottomGap,
      }}
    >
      <GlassSurface
        layout={{ padding: layout.screenPadding }}
        style={{ cornerRadius: layout.cardRadius, cornerCurve: 'continuous' }}
      >
        {children}
      </GlassSurface>
    </View>
  );
}

export default ControlsSheet;
