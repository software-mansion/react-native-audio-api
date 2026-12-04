import { View } from 'nitro-ui-renderer';

import { colors } from '../styles';
import AppIcon, { type AppIconName } from './AppIcon';

interface IconBadgeProps {
  icon: AppIconName;
  color: string;
  size?: number;
}

/** Light badge colours need a dark glyph to keep enough contrast. */
const darkGlyphBadges: readonly string[] = [colors.yellow];

/** A rounded-square colour tile holding a white glyph, as in iOS Settings rows. */
function IconBadge({ icon, color, size = 30 }: IconBadgeProps) {
  const glyphColor = darkGlyphBadges.includes(color)
    ? colors.onAccent
    : colors.textPrimary;

  return (
    <View
      layout={{
        width: size,
        height: size,
        alignItems: 'center',
        justifyContent: 'center',
      }}
      style={{ cornerRadius: size * 0.27, background: color }}
    >
      <AppIcon name={icon} size={size * 0.6} color={glyphColor} />
    </View>
  );
}

export default IconBadge;
