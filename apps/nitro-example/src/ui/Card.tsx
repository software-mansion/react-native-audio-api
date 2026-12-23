import { View } from 'nitro-ui-renderer';

import { useTap } from './gestures';
import { Label } from './Label';

interface CardProps {
  title: string;
  subtitle: string;
  /** The gradient's ends, with the glow's colour between them. */
  colors: readonly [from: string, glow: string, to: string];
  isLarge?: boolean;
  onPick: () => void;
}

export function Card({
  title,
  subtitle,
  colors,
  isLarge = false,
  onPick,
}: CardProps) {
  const gestures = useTap(onPick);
  return (
    <View
      gestureRecognizers={gestures}
      layout={{
        paddingHorizontal: isLarge ? 24 : 18,
        paddingVertical: isLarge ? 36 : 18,
        borderWidth: 2,
        flexDirection: 'row',
        alignItems: 'center',
        gap: 12,
      }}
      style={{
        background: {
          type: 'linear-gradient',
          colors: [colors[0], colors[2]],
          start: { x: 0, y: 0 },
          end: { x: 1, y: 1 },
        },
        borderColor: 'rgba(255,255,255,0.7)',
        cornerRadius: 24,
        boxShadow: [
          { offsetX: 0, offsetY: 6, blurRadius: 30, color: colors[1] },
        ],
      }}
    >
      <View layout={{ flex: 1 }}>
        <Label fontSize={isLarge ? 32 : 24}>{title}</Label>
        <Label
          fontSize={isLarge ? 16 : 14}
          fontWeight="semibold"
          color="rgba(255,255,255,0.85)"
        >
          {subtitle}
        </Label>
      </View>
      <Label fontSize={26}>▶</Label>
    </View>
  );
}
