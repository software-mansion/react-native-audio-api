import { Text } from 'nitro-ui-renderer';

import { colors } from '../styles';
import GlassSurface from './GlassSurface';

interface ButtonProps {
  title: string;
  onPress: () => void;
  disabled?: boolean;
  /** The button grows past this to fit its title. */
  minWidth?: number;
}

const height = 44;

/**
 * A liquid glass capsule sized to its title. Before iOS 26 it falls back to a
 * plain surface capsule.
 */
function Button({ title, onPress, disabled = false, minWidth = 100 }: ButtonProps) {
  return (
    <GlassSurface
      onPress={onPress}
      disabled={disabled}
      layout={{
        alignSelf: 'center',
        height,
        minWidth,
        paddingHorizontal: 20,
        alignItems: 'center',
        justifyContent: 'center',
      }}
      style={{ cornerRadius: height / 2 }}
    >
      <Text
        fontSize={15}
        fontWeight="semibold"
        numberOfLines={1}
        color={disabled ? colors.textMuted : colors.textPrimary}
      >
        {title}
      </Text>
    </GlassSurface>
  );
}

export default Button;
