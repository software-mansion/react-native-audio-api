import { Text } from 'nitro-ui-renderer';
import type { ColorValue } from 'nitro-ui-renderer';

import glyphMap from '../../assets/icons/nanoicons/app.glyphmap.json';
import iconFont from '../../assets/icons/nanoicons/app.ttf';

export type AppIconName = keyof typeof glyphMap.i;

interface AppIconProps {
  name: AppIconName;
  size: number;
  color: ColorValue;
}

/**
 * An icon from `assets/icons/app`, drawn as a glyph of the font that
 * react-native-nano-icons generates for the React Native example app
 * (regenerate it there, then copy `assets/icons/nanoicons`).
 */
function AppIcon({ name, size, color }: AppIconProps) {
  const [, layers] = glyphMap.i[name] as [number, [number, string][]];
  const [codePoint] = layers[0];
  return (
    <Text
      font={iconFont}
      fontSize={size}
      lineHeight={size}
      color={color}
      textAlign="center"
      layout={{ width: size, height: size }}
    >
      {String.fromCodePoint(codePoint)}
    </Text>
  );
}

export default AppIcon;
