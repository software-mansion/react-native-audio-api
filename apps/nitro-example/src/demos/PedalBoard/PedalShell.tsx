import type { PropsWithChildren } from 'react';
import { Text, View } from 'nitro-ui-renderer';
import type { AudioContext, GainNode } from 'nitro-audio-api';

import { colors, layout } from '../../styles';
import { Pressable } from '../../ui/Pressable';

/** The board slot a pedal is wired into, between `inputNode` and `outputNode`. */
export interface PedalProps {
  context: AudioContext;
  inputNode: GainNode;
  outputNode: GainNode;
}

type PedalShellProps = PropsWithChildren<{
  name: string;
  /** Accent used for the side stripe, the lit LED and the active controls. */
  color: string;
  isActive: boolean;
  onToggle: () => void;
}>;

const stompSize = 44;
const ledSize = 10;

/**
 * Card chrome shared by every pedal: a colour stripe, the brand / model header,
 * and the LED + footswitch that toggles the effect. Children are laid out in a
 * row as the pedal's controls.
 */
function PedalShell({
  name,
  color,
  isActive,
  onToggle,
  children,
}: PedalShellProps) {
  return (
    <View
      layout={{
        borderWidth: 1,
        paddingVertical: 16,
        paddingHorizontal: 18,
        gap: 14,
        overflow: 'hidden',
      }}
      style={{
        background: colors.surface,
        cornerRadius: layout.cardRadius,
        borderColor: isActive ? `${color}66` : colors.track,
      }}
    >
      <View
        layout={{ position: 'absolute', left: 0, top: 0, bottom: 0, width: 4 }}
        style={{ background: color }}
      />
      <View
        layout={{
          flexDirection: 'row',
          alignItems: 'center',
          justifyContent: 'space-between',
        }}
      >
        <View>
          <Text fontSize={10} fontWeight="bold" color={colors.textMuted}>
            RN AUDIO API
          </Text>
          <Text
            fontSize={22}
            fontWeight="bold"
            color={isActive ? color : colors.textPrimary}
          >
            {name}
          </Text>
        </View>
        <View layout={{ flexDirection: 'row', alignItems: 'center', gap: 12 }}>
          <View
            layout={{ width: ledSize, height: ledSize }}
            style={{
              cornerRadius: ledSize / 2,
              background: isActive ? color : colors.recess,
              boxShadow: isActive
                ? [{ offsetX: 0, offsetY: 0, blurRadius: 6, color }]
                : [],
            }}
          />
          <Pressable
            onPress={onToggle}
            layout={{
              width: stompSize,
              height: stompSize,
              borderWidth: 1,
              alignItems: 'center',
              justifyContent: 'center',
            }}
            style={{
              cornerRadius: stompSize / 2,
              background: colors.surfacePressed,
              borderColor: isActive ? `${color}99` : colors.track,
            }}
          >
            <PowerGlyph color={isActive ? color : colors.textMuted} />
          </Pressable>
        </View>
      </View>
      <View
        layout={{
          flexDirection: 'row',
          justifyContent: 'space-evenly',
          alignItems: 'flex-start',
        }}
      >
        {children}
      </View>
    </View>
  );
}

export default PedalShell;

const glyphSize = 20;
const glyphStroke = 2.6;
const glyphRingSize = 18;
const glyphGapWidth = 9;

/**
 * The icon font has no power symbol, so the footswitch draws one from views: a
 * ring, a notch in the footswitch's colour that opens it at the top, and the
 * stem standing in the opening.
 */
function PowerGlyph({ color }: { color: string }) {
  return (
    <View
      isUserInteractionEnabled={false}
      layout={{ width: glyphSize, height: glyphSize, alignItems: 'center' }}
    >
      <View
        layout={{
          position: 'absolute',
          bottom: 0,
          width: glyphRingSize,
          height: glyphRingSize,
          borderWidth: glyphStroke,
        }}
        style={{ cornerRadius: glyphRingSize / 2, borderColor: color }}
      />
      <View
        layout={{
          position: 'absolute',
          top: 0,
          width: glyphGapWidth,
          height: glyphSize / 2,
        }}
        style={{ background: colors.surfacePressed }}
      />
      <View
        layout={{
          position: 'absolute',
          top: 0,
          width: glyphStroke,
          height: glyphSize / 2,
        }}
        style={{ cornerRadius: glyphStroke / 2, background: color }}
      />
    </View>
  );
}
