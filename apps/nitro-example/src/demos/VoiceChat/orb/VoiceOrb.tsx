import { useEffect, useLayoutEffect, useRef } from 'react';
import type { FC } from 'react';
import { View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { useTap } from '../../../ui/gestures';
import { orbPalettes } from './orbPalettes';
import type { OrbColor, OrbPalette, OrbState } from './orbPalettes';
import { useOrbTapAnimation } from './useOrbTapAnimation';

interface VoiceOrbProps {
  state: OrbState;
  /** Speech detected on the microphone. Only this moves the listening orb. */
  hearing: boolean;
  size: number;
  onPress: () => void;
}

const MAX_FRAME_DELTA_SECONDS = 0.05;
/** How fast colours and motion follow a change of state. */
const BLEND_SECONDS = 0.18;
const TIME_WRAP_SECONDS = 900;

/** The resting disc's share of `size`; the rest is room to swell and glow. */
const REST_RADIUS = 0.76;
const TURN_DEGREES_PER_SECOND = 24;
/** A colour channel further than this from its target is still blending. */
const COLOR_TOLERANCE = 0.5 / 255;

type OrbAppearance = OrbPalette & {
  time: number;
  listening: number;
  speaking: number;
};

const paletteChannels = ['primary', 'accent', 'highlight'] as const;

function approachColor(current: OrbColor, target: OrbColor, blend: number) {
  for (let i = 0; i < 3; i += 1) {
    current[i] += (target[i] - current[i]) * blend;
  }
}

function hasPalette(appearance: OrbAppearance, target: OrbAppearance) {
  return paletteChannels.every((channel) =>
    appearance[channel].every(
      (value, i) => Math.abs(value - target[channel][i]) < COLOR_TOLERANCE
    )
  );
}

function restingAppearance(state: OrbState): OrbAppearance {
  const palette = orbPalettes[state];
  return {
    primary: [...palette.primary],
    accent: [...palette.accent],
    highlight: [...palette.highlight],
    time: 0,
    listening: 0,
    speaking: 0,
  };
}

/** A `0xRRGGBBAA` number, the form a view ref takes its colours in. */
function packColor([red, green, blue]: OrbColor, alpha = 1) {
  const byte = (value: number) =>
    Math.round(Math.min(1, Math.max(0, value)) * 255);
  return (
    byte(red) * 0x1000000 +
    byte(green) * 0x10000 +
    byte(blue) * 0x100 +
    byte(alpha)
  );
}

/**
 * The voice chat's orb, drawn with views: a disc filled with a slowly turning
 * gradient, a soft highlight drifting inside it and a halo behind it. Its
 * palette follows the session state, it swells and glows while someone is
 * talking, and tapping it starts or ends the conversation. The motion is
 * decorative, not a measurement of loudness.
 */
const VoiceOrb: FC<VoiceOrbProps> = ({ state, hearing, size, onPress }) => {
  const { ref: tapRef, pulse } = useOrbTapAnimation();
  const haloRef = useRef<ViewRef>(null);
  const discRef = useRef<ViewRef>(null);
  const liquidRef = useRef<ViewRef>(null);
  const highlightRef = useRef<ViewRef>(null);

  const diameter = Math.round(size * REST_RADIUS);
  const highlightDiameter = Math.round(diameter * 0.56);

  const target = useRef(restingAppearance(state));
  const appearance = useRef(restingAppearance(state));
  useEffect(() => {
    target.current = {
      ...restingAppearance(state),
      // Listening colours stay on while the mic is open; motion needs speech.
      listening: state === 'listening' && hearing ? 1 : 0,
      speaking: state === 'speaking' ? 1 : 0,
    };
  }, [state, hearing]);

  useLayoutEffect(() => {
    const paintColors = () => {
      const { primary, accent, highlight } = appearance.current;
      haloRef.current?.setBackgroundColor(packColor(primary));
      liquidRef.current?.setBackgroundGradient({
        colors: [packColor(primary), packColor(accent)],
        start: { x: 0, y: 0 },
        end: { x: 1, y: 1 },
      });
      highlightRef.current?.setBackgroundGradient({
        colors: [packColor(highlight, 0.85), packColor(highlight, 0)],
      });
    };

    const pose = () => {
      const { time, listening, speaking } = appearance.current;
      const beat = 0.5 + 0.5 * Math.sin(time * 4.2);
      const swell =
        (REST_RADIUS +
          listening * (0.02 + beat * 0.045) +
          speaking * (0.025 + beat * 0.06)) /
        REST_RADIUS;
      const glow = 0.08 + listening * 0.42 + speaking * 0.9;
      const haloScale = swell * (1.05 + glow * 0.1);

      discRef.current?.setScale(swell, swell, 1);
      liquidRef.current?.setRotation(time * TURN_DEGREES_PER_SECOND);
      highlightRef.current?.setTranslation(
        Math.sin(time * 0.9) * diameter * 0.08,
        Math.cos(time * 0.7) * diameter * 0.05,
        0
      );
      const halo = haloRef.current;
      if (halo) {
        halo.setScale(haloScale, haloScale, 1);
        halo.opacity = Math.min(0.45, glow * 0.4);
      }
    };

    paintColors();
    pose();

    let frame = 0;
    let previousFrameAt = performance.now();
    const step = () => {
      const now = performance.now();
      const dt = Math.min(
        MAX_FRAME_DELTA_SECONDS,
        Math.max(0, (now - previousFrameAt) / 1000)
      );
      previousFrameAt = now;

      const current = appearance.current;
      const goal = target.current;
      const blend = 1 - Math.exp(-dt / BLEND_SECONDS);
      current.listening += (goal.listening - current.listening) * blend;
      current.speaking += (goal.speaking - current.speaking) * blend;
      if (!hasPalette(current, goal)) {
        for (const channel of paletteChannels) {
          approachColor(current[channel], goal[channel], blend);
        }
        paintColors();
      }
      current.time =
        (current.time +
          dt * (0.75 + current.listening * 0.45 + current.speaking * 1.8)) %
        TIME_WRAP_SECONDS;
      pose();

      frame = requestAnimationFrame(step);
    };
    frame = requestAnimationFrame(step);
    return () => cancelAnimationFrame(frame);
  }, [diameter]);

  const gestures = useTap(() => {
    pulse();
    onPress();
  });

  const inset = (size - diameter) / 2;
  return (
    <View
      ref={tapRef}
      gestureRecognizers={gestures}
      layout={{
        alignSelf: 'center',
        width: size,
        height: size,
        alignItems: 'center',
        justifyContent: 'center',
      }}
    >
      <View
        ref={haloRef}
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          left: inset,
          top: inset,
          width: diameter,
          height: diameter,
        }}
        style={{ cornerRadius: diameter / 2 }}
      />
      <View
        ref={discRef}
        isUserInteractionEnabled={false}
        layout={{ width: diameter, height: diameter, alignItems: 'center' }}
      >
        <View
          ref={liquidRef}
          layout={{
            position: 'absolute',
            left: 0,
            top: 0,
            width: diameter,
            height: diameter,
          }}
          style={{ cornerRadius: diameter / 2 }}
        />
        <View
          ref={highlightRef}
          layout={{
            marginTop: diameter * 0.1,
            width: highlightDiameter,
            height: highlightDiameter,
          }}
          style={{ cornerRadius: highlightDiameter / 2 }}
        />
      </View>
    </View>
  );
};

export default VoiceOrb;
