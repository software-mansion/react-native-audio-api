import { Text, View } from 'nitro-ui-renderer';

import { colors } from '../styles';
import { Pressable } from '../ui/Pressable';

export interface SegmentedControlOption<T extends string> {
  value: T;
  label: string;
}

interface SegmentedControlProps<T extends string> {
  options: ReadonlyArray<SegmentedControlOption<T>>;
  value: T;
  onChange: (value: T) => void;
  /** Fills the selected segment. */
  color?: string;
}

const height = 32;
const inset = 2;

/** A row of 2–5 mutually exclusive options. */
function SegmentedControl<T extends string>({
  options,
  value,
  onChange,
  color = colors.surfacePressed,
}: SegmentedControlProps<T>) {
  return (
    <View
      layout={{ flexDirection: 'row', height, padding: inset, alignSelf: 'stretch' }}
      style={{ cornerRadius: height / 2, background: colors.track }}
    >
      {options.map((option) => {
        const isSelected = option.value === value;
        return (
          <Pressable
            key={option.value}
            onPress={() => onChange(option.value)}
            layout={{ flex: 1, alignItems: 'center', justifyContent: 'center' }}
            style={{
              cornerRadius: (height - inset * 2) / 2,
              background: isSelected ? color : 'transparent',
            }}
          >
            <Text
              fontSize={13}
              fontWeight={isSelected ? 'semibold' : 'regular'}
              color={colors.textPrimary}
              numberOfLines={1}
            >
              {option.label}
            </Text>
          </Pressable>
        );
      })}
    </View>
  );
}

export default SegmentedControl;
