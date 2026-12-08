import { memo, useEffect, useRef } from 'react';
import { Text, View } from 'nitro-ui-renderer';
import type { Corner, ViewRef } from 'nitro-ui-renderer';

import { colors } from '../../styles';
import { usePress } from '../../ui/gestures';
import type { KeyboardScroll } from './keyboardScroll';
import {
  blackKeyHeight,
  blackKeys,
  blackKeyWidth,
  keyboardWidth,
  type PianoKey,
  whiteKeyHeight,
  whiteKeys,
  whiteKeyWidth,
} from './keys';

const keyGap = 1.5;

const palette = {
  ivory: '#f6f5f0',
  ivoryPressed: '#ffc9c6',
  whiteLip: '#d8d6ce',
  whiteLipPressed: '#e9a19d',
  ebony: '#0f1016',
  ebonyFace: '#2a2c37',
  ebonyFacePressed: colors.accent,
  keySlip: '#11131c',
  felt: '#7d2633',
  label: '#9ba1b9',
};

const bottomCorners: Corner[] = ['bottomLeft', 'bottomRight'];

interface KeyProps {
  pianoKey: PianoKey;
  isPressed: boolean;
  onNoteOn: (midi: number) => void;
  onNoteOff: (midi: number) => void;
}

/** Plays the key from the moment a finger lands on it until it lifts. */
function useKeyPress({ pianoKey, onNoteOn, onNoteOff }: KeyProps) {
  const isHeld = useRef(false);

  return usePress({
    onPressIn: () => {
      isHeld.current = true;
      onNoteOn(pianoKey.midi);
    },
    onPressOut: () => {
      if (isHeld.current) {
        isHeld.current = false;
        onNoteOff(pianoKey.midi);
      }
    },
  });
}

const WhiteKey = memo(function WhiteKey(props: KeyProps) {
  const { pianoKey, isPressed } = props;
  const press = useKeyPress(props);

  return (
    <View
      gestureRecognizers={press}
      layout={{
        position: 'absolute',
        top: 0,
        left: pianoKey.x,
        width: whiteKeyWidth - keyGap,
        height: whiteKeyHeight,
      }}
      style={{
        cornerRadius: 6,
        maskedCorners: bottomCorners,
        background: isPressed ? palette.whiteLipPressed : palette.whiteLip,
      }}
    >
      {/* The key top; the body shows below it as the rounded front edge. */}
      <View
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          top: 0,
          left: 0,
          right: 0,
          bottom: isPressed ? 3 : 9,
          overflow: 'hidden',
          alignItems: 'center',
          justifyContent: 'flex-end',
        }}
        style={{
          cornerRadius: 5,
          maskedCorners: bottomCorners,
          background: isPressed ? palette.ivoryPressed : palette.ivory,
        }}
      >
        <View
          layout={{
            position: 'absolute',
            top: 0,
            left: 0,
            right: 0,
            height: 6,
          }}
          style={{ background: 'rgba(0, 0, 0, 0.22)' }}
        />
        <View
          layout={{
            position: 'absolute',
            top: 6,
            left: 0,
            right: 0,
            height: 10,
          }}
          style={{ background: 'rgba(0, 0, 0, 0.07)' }}
        />
        {pianoKey.midi % 12 === 0 && (
          <Text
            fontSize={10}
            fontWeight="semibold"
            color={palette.label}
            layout={{ marginBottom: 6 }}
          >
            {pianoKey.name}
          </Text>
        )}
      </View>
    </View>
  );
});

const BlackKey = memo(function BlackKey(props: KeyProps) {
  const { pianoKey, isPressed } = props;
  const press = useKeyPress(props);

  return (
    <View
      gestureRecognizers={press}
      layout={{
        position: 'absolute',
        top: 0,
        left: pianoKey.x,
        width: blackKeyWidth,
        height: blackKeyHeight,
      }}
      style={{
        cornerRadius: 4,
        maskedCorners: bottomCorners,
        background: palette.ebony,
      }}
    >
      <View
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          top: 0,
          left: 3,
          right: 3,
          bottom: isPressed ? 5 : 12,
        }}
        style={{
          cornerRadius: 3,
          maskedCorners: bottomCorners,
          background: isPressed ? palette.ebonyFacePressed : palette.ebonyFace,
        }}
      />
    </View>
  );
});

interface KeyboardProps {
  scroll: KeyboardScroll;
  pressedKeys: ReadonlySet<number>;
  onNoteOn: (midi: number) => void;
  onNoteOff: (midi: number) => void;
}

/**
 * The 88-key keyboard, of which the screen shows a part: the keys are one wide
 * view moved by `scroll`. Every key follows its own finger from touch-down to
 * release, so chords work; a finger sliding off a key keeps holding that key,
 * because a NitroUI recognizer reports no touch position. Touching the keys
 * plays them, so the keyboard is scrolled from outside (overview strip, octave
 * stepper).
 */
function Keyboard({ scroll, pressedKeys, onNoteOn, onNoteOff }: KeyboardProps) {
  const keys = useRef<ViewRef>(null);

  useEffect(
    () =>
      scroll.subscribe((offset) => keys.current?.setTranslation(-offset, 0, 0)),
    [scroll]
  );

  return (
    <View>
      <View
        layout={{ height: 18, justifyContent: 'flex-end' }}
        style={{ background: palette.keySlip }}
      >
        <View layout={{ height: 3 }} style={{ background: palette.felt }} />
      </View>
      <View layout={{ height: whiteKeyHeight, overflow: 'hidden' }}>
        <View
          ref={keys}
          layout={{
            position: 'absolute',
            top: 0,
            left: 0,
            width: keyboardWidth,
            height: whiteKeyHeight,
          }}
          style={{ background: palette.ebony }}
        >
          {whiteKeys.map((key) => (
            <WhiteKey
              key={key.midi}
              pianoKey={key}
              isPressed={pressedKeys.has(key.midi)}
              onNoteOn={onNoteOn}
              onNoteOff={onNoteOff}
            />
          ))}
          {blackKeys.map((key) => (
            <BlackKey
              key={key.midi}
              pianoKey={key}
              isPressed={pressedKeys.has(key.midi)}
              onNoteOn={onNoteOn}
              onNoteOff={onNoteOff}
            />
          ))}
        </View>
      </View>
    </View>
  );
}

export default Keyboard;
