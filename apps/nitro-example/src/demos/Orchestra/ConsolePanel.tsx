import { memo, useRef } from 'react';
import type { FC } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { Button, Card } from '../../components';
import { colors, typography } from '../../styles';
import { usePan } from '../../ui/gestures';
import { NEUTRAL_CONSOLE } from './Console';
import type { ConsoleSettings } from './Console';
import { clamp } from './Voices';

interface ConsolePanelProps {
  settings: ConsoleSettings;
  onChange: (settings: ConsoleSettings) => void;
  accent: string;
}

const ConsolePanel: FC<ConsolePanelProps> = ({
  settings,
  onChange,
  accent,
}) => {
  const update = (patch: Partial<ConsoleSettings>) =>
    onChange({ ...settings, ...patch });

  return (
    <Card>
      <View
        layout={{
          flexDirection: 'row',
          alignItems: 'center',
          justifyContent: 'space-between',
        }}
      >
        <Text {...typography.sectionTitle}>Console</Text>
        <Button
          title="Reset"
          onPress={() => onChange(NEUTRAL_CONSOLE)}
          minWidth={80}
        />
      </View>

      <XYPad
        x={settings.cutoff}
        y={settings.resonance}
        accent={accent}
        onChange={(cutoff, resonance) => update({ cutoff, resonance })}
      />
      <Text {...typography.hint}>
        Filter: left darker, right brighter, up more resonance
      </Text>
    </Card>
  );
};

interface XYPadProps {
  /** 0..1, left to right. */
  x: number;
  /** 0..1, bottom to top. */
  y: number;
  accent: string;
  onChange: (x: number, y: number) => void;
}

const PAD_HEIGHT = 120;
const KNOB_SIZE = 28;
const HAIRLINE_WIDTH = 0.5;

// Drag anywhere on the pad: the knob moves by the drag distance from where it
// was, because a NitroUI pan reports no touch position.
const XYPad: FC<XYPadProps> = ({ x, y, accent, onChange }) => {
  const dragStart = useRef({ x, y });

  const gestures = usePan({
    onBegin: () => {
      dragStart.current = { x, y };
    },
    onChange: ({ translationX, translationY, view }) => {
      // The knob's centre travels inset by its radius, so it never leaves the pad.
      const travelX = view.getFrame().width - KNOB_SIZE;
      if (travelX <= 0) {
        return;
      }
      onChange(
        clamp(dragStart.current.x + translationX / travelX, 0, 1),
        clamp(
          dragStart.current.y - translationY / (PAD_HEIGHT - KNOB_SIZE),
          0,
          1
        )
      );
    },
  });

  return (
    <View
      gestureRecognizers={gestures}
      layout={{ height: PAD_HEIGHT, overflow: 'hidden' }}
      style={{ cornerRadius: 12, background: colors.recess }}
    >
      <View
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          top: 0,
          bottom: 0,
          left: '50%',
          width: HAIRLINE_WIDTH,
        }}
        style={{ background: colors.track }}
      />
      <View
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          left: 0,
          right: 0,
          top: '50%',
          height: HAIRLINE_WIDTH,
        }}
        style={{ background: colors.track }}
      />
      <View
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          // x of the knob's travel, the pad's width less the knob.
          left: `${x * 100}%`,
          marginLeft: -x * KNOB_SIZE,
          top: (1 - y) * (PAD_HEIGHT - KNOB_SIZE),
          width: KNOB_SIZE,
          height: KNOB_SIZE,
          borderWidth: 2,
        }}
        style={{
          cornerRadius: KNOB_SIZE / 2,
          background: accent,
          borderColor: colors.textPrimary,
        }}
      />
    </View>
  );
};

// Memoised: the screen above re-renders on every status tick.
export default memo(ConsolePanel);
