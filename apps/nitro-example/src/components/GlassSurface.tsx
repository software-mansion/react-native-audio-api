import type { ComponentProps } from 'react';
import { isLiquidGlassSupported, LiquidGlassView } from 'nitro-ui-glass';
import { View } from 'nitro-ui-renderer';

import { colors } from '../styles';
import { useTap } from '../ui/gestures';
import { Pressable } from '../ui/Pressable';

type GlassProps = ComponentProps<typeof LiquidGlassView>;

interface GlassSurfaceProps
  extends Pick<GlassProps, 'layout' | 'style' | 'tintColor' | 'children'> {
  /** Makes the surface a button. */
  onPress?: () => void;
  disabled?: boolean;
  /** Fill where liquid glass is unavailable; defaults to `surface`. */
  fallbackColor?: string;
}

/**
 * Dark liquid glass. Before iOS 26 and on Android it is a plain `surface`
 * fill, which dims for a moment when tapped. The glass itself is never
 * dimmed: it stops rendering its material under an animated opacity, and
 * shows a press by itself when `interactive`.
 */
function GlassSurface({
  onPress,
  disabled = false,
  fallbackColor = colors.surface,
  layout,
  style,
  tintColor,
  children,
}: GlassSurfaceProps) {
  const isButton = onPress !== undefined;
  const gestures = useTap(() => onPress?.(), isButton && !disabled);

  if (!isLiquidGlassSupported) {
    const fallbackStyle = { ...style, background: fallbackColor };
    return isButton ? (
      <Pressable
        onPress={onPress}
        disabled={disabled}
        layout={layout}
        style={fallbackStyle}
      >
        {children}
      </Pressable>
    ) : (
      <View layout={layout} style={fallbackStyle}>
        {children}
      </View>
    );
  }

  return (
    <LiquidGlassView
      colorScheme="dark"
      interactive={isButton && !disabled}
      tintColor={tintColor}
      gestureRecognizers={isButton ? gestures : undefined}
      layout={layout}
      style={style}
    >
      {children}
    </LiquidGlassView>
  );
}

export default GlassSurface;
