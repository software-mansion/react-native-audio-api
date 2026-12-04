import { Text, View } from 'nitro-ui-renderer';

import { colors, typography } from '../styles';
import { Pressable } from '../ui/Pressable';
import AppIcon, { type AppIconName } from './AppIcon';
import GlassSurface from './GlassSurface';
import Spinner from './Spinner';

interface RoundButtonProps {
  /** A glyph from the icon font, or `stop` for a filled square the font lacks. */
  icon: AppIconName | 'stop';
  onPress: () => void;
  /** Small caption rendered under the circle. */
  label?: string;
  size?: number;
  /** Defaults to 42% of `size`. */
  iconSize?: number;
  color?: string;
  /** Defaults to `color` on `outline`, `textPrimary` otherwise. */
  iconColor?: string;
  /**
   * `solid` fills the circle with `color` and glows; `outline` keeps a surface
   * circle with a tinted glyph; `glass` is a liquid glass circle, tinted with
   * `color` only while `selected`.
   */
  variant?: 'solid' | 'outline' | 'glass';
  selected?: boolean;
  /** Replaces the glyph with a spinner. */
  loading?: boolean;
  disabled?: boolean;
}

/** A circular icon button for transport-style and toolbar controls. */
function RoundButton({
  icon,
  onPress,
  label,
  size = 64,
  iconSize = size * 0.42,
  color = colors.accent,
  iconColor,
  variant = 'solid',
  selected = false,
  loading = false,
  disabled = false,
}: RoundButtonProps) {
  const isSolid = variant === 'solid';
  const isGlass = variant === 'glass';
  const glyphColor =
    isGlass && disabled
      ? colors.textMuted
      : (iconColor ?? (variant === 'outline' ? color : colors.textPrimary));

  const glyph = loading ? (
    <Spinner color={glyphColor} />
  ) : icon === 'stop' ? (
    <View
      layout={{ width: size * 0.34, height: size * 0.34 }}
      style={{ cornerRadius: 5, background: glyphColor }}
    />
  ) : (
    <AppIcon name={icon} color={glyphColor} size={iconSize} />
  );

  const circleLayout = {
    width: size,
    height: size,
    alignItems: 'center',
    justifyContent: 'center',
  } as const;

  return (
    <View layout={{ alignItems: 'center', gap: 8 }}>
      {isGlass ? (
        <GlassSurface
          onPress={onPress}
          disabled={disabled}
          tintColor={selected ? color : undefined}
          fallbackColor={selected ? color : undefined}
          layout={circleLayout}
          style={{ cornerRadius: size / 2 }}
        >
          {glyph}
        </GlassSurface>
      ) : (
        <Pressable
          onPress={onPress}
          disabled={disabled}
          layout={{ ...circleLayout, borderWidth: 1 }}
          style={{
            cornerRadius: size / 2,
            background: isSolid ? color : colors.surfacePressed,
            borderColor: isSolid ? color : colors.track,
            opacity: disabled ? 0.35 : 1,
            boxShadow: isSolid
              ? [{ offsetX: 0, offsetY: 6, blurRadius: 14, color: `${color}73` }]
              : [],
          }}
        >
          {glyph}
        </Pressable>
      )}
      {label ? <Text {...typography.caption}>{label.toUpperCase()}</Text> : null}
    </View>
  );
}

export default RoundButton;
