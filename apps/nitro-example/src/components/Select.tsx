import { useState } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { colors } from '../styles';
import { Pressable } from '../ui/Pressable';
import AppIcon from './AppIcon';

interface SelectProps<T extends string> {
  value: T;
  options: T[];
  onChange: (value: T) => void;
}

const height = 44;

/**
 * A capsule showing the current option; tapping it unfolds the options under
 * it, in the layout flow. NitroUI has no pull-down menu.
 */
function Select<T extends string>({ value, options, onChange }: SelectProps<T>) {
  const [isOpen, setIsOpen] = useState(false);

  return (
    <View
      layout={{ overflow: 'hidden' }}
      style={{ cornerRadius: height / 2, background: colors.surface }}
    >
      <Pressable
        onPress={() => setIsOpen((open) => !open)}
        layout={{
          height,
          paddingHorizontal: 16,
          flexDirection: 'row',
          alignItems: 'center',
          gap: 8,
        }}
      >
        <Text
          fontSize={15}
          color={colors.textPrimary}
          numberOfLines={1}
          layout={{ flex: 1 }}
        >
          {value}
        </Text>
        <AppIcon name="chevrons-up-down" size={16} color={colors.textMuted} />
      </Pressable>
      {isOpen &&
        options.map((option) => (
          <Pressable
            key={option}
            onPress={() => {
              setIsOpen(false);
              onChange(option);
            }}
            layout={{ height, paddingHorizontal: 16, justifyContent: 'center' }}
            style={{
              background:
                option === value ? colors.surfacePressed : 'transparent',
            }}
          >
            <Text fontSize={15} color={colors.textPrimary} numberOfLines={1}>
              {option}
            </Text>
          </Pressable>
        ))}
    </View>
  );
}

export default Select;
