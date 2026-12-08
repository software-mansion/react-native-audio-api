import { memo, useEffect, useRef } from 'react';
import { View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { colors } from '../../styles';
import { usePan } from '../../ui/gestures';
import type { KeyboardScroll } from './keyboardScroll';
import { blackKeys, blackKeyWidth, keyboardWidth, whiteKeys } from './keys';

const height = 40;
const whiteKeyGap = 0.5;

interface MiniKeysProps {
  width: number;
  pressedKeys: ReadonlySet<number>;
}

const MiniKeys = memo(function MiniKeys({ width, pressedKeys }: MiniKeysProps) {
  const scale = width / keyboardWidth;

  return (
    <>
      <View
        layout={{
          position: 'absolute',
          top: 0,
          right: 0,
          bottom: 0,
          left: 0,
          flexDirection: 'row',
        }}
      >
        {whiteKeys.map((key) => (
          <View
            key={key.midi}
            layout={{ flex: 1, marginRight: whiteKeyGap }}
            style={{
              background: pressedKeys.has(key.midi) ? colors.accent : '#d8d7d1',
            }}
          />
        ))}
      </View>
      {blackKeys.map((key) => (
        <View
          key={key.midi}
          layout={{
            position: 'absolute',
            top: 0,
            left: key.x * scale,
            width: blackKeyWidth * scale,
            height: height * 0.6,
          }}
          style={{
            background: pressedKeys.has(key.midi) ? colors.accent : '#0f1016',
          }}
        />
      ))}
    </>
  );
});

interface KeyboardOverviewProps {
  scroll: KeyboardScroll;
  /** Width of the strip itself. */
  width: number;
  viewportWidth: number;
  pressedKeys: ReadonlySet<number>;
}

/**
 * A miniature of the whole keyboard with a window marking the visible part.
 * Dragging along it moves the window, and the keyboard with it, by the drag
 * distance (a NitroUI pan reports no touch position); this is the scroll
 * gesture, because touching the keys themselves plays them.
 */
function KeyboardOverview({
  scroll,
  width,
  viewportWidth,
  pressedKeys,
}: KeyboardOverviewProps) {
  const scale = width / keyboardWidth;
  const maxOffset = Math.max(0, keyboardWidth - viewportWidth);
  const windowView = useRef<ViewRef>(null);
  const dragStartOffset = useRef(0);

  const pan = usePan({
    onBegin: () => {
      dragStartOffset.current = scroll.offset;
    },
    onChange: ({ translationX }) => {
      if (scale === 0) {
        return;
      }

      const target = dragStartOffset.current + translationX / scale;
      scroll.jumpTo(Math.min(maxOffset, Math.max(0, target)));
    },
  });

  useEffect(
    () =>
      scroll.subscribe((offset) =>
        windowView.current?.setTranslation(offset * scale, 0, 0)
      ),
    [scroll, scale]
  );

  return (
    <View
      gestureRecognizers={pan}
      layout={{ height, overflow: 'hidden' }}
      style={{ cornerRadius: 10, background: '#0f1016' }}
    >
      {width > 0 && <MiniKeys width={width} pressedKeys={pressedKeys} />}
      <View
        ref={windowView}
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          top: 0,
          bottom: 0,
          left: 0,
          width: Math.min(width, viewportWidth * scale),
          borderWidth: 2,
        }}
        style={{
          cornerRadius: 10,
          borderColor: colors.accent,
          background: 'rgba(255, 119, 116, 0.12)',
        }}
      />
    </View>
  );
}

export default KeyboardOverview;
