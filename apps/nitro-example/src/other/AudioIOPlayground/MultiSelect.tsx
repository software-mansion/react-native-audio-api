import { useState } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { AppIcon, Button } from '../../components';
import { colors } from '../../styles';
import { Pressable } from '../../ui/Pressable';

interface MultiSelectProps<T extends string> {
  values: T[];
  options: T[];
  onChange: (values: T[]) => void;
}

const triggerHeight = 44;

/**
 * A `Select`-style trigger for several choices. It unfolds the options under
 * it, in the layout flow, as `Select` does; taps toggle options and Done folds
 * them away.
 */
function MultiSelect<T extends string>(props: MultiSelectProps<T>) {
  const { values, options, onChange } = props;
  const [isOpen, setIsOpen] = useState(false);

  const toggle = (option: T) =>
    onChange(
      values.includes(option)
        ? values.filter((value) => value !== option)
        : [...values, option]
    );

  return (
    <View
      layout={{ overflow: 'hidden' }}
      style={{ cornerRadius: triggerHeight / 2, background: colors.surface }}
    >
      <Pressable
        onPress={() => setIsOpen((open) => !open)}
        layout={{
          height: triggerHeight,
          paddingHorizontal: 16,
          flexDirection: 'row',
          alignItems: 'center',
          gap: 8,
        }}
      >
        <Text
          color={colors.textPrimary}
          fontSize={15}
          numberOfLines={1}
          layout={{ flex: 1 }}
        >
          {values.length ? values.join(', ') : 'none'}
        </Text>
        <AppIcon name="chevrons-up-down" size={16} color={colors.textMuted} />
      </Pressable>
      {isOpen && (
        <View
          layout={{ gap: 12, padding: 16 }}
          style={{ background: colors.recess }}
        >
          {options.map((option) => (
            <Pressable
              key={option}
              onPress={() => toggle(option)}
              layout={{
                flexDirection: 'row',
                alignItems: 'center',
                gap: 12,
                paddingVertical: 6,
              }}
            >
              <AppIcon
                name={values.includes(option) ? 'circle-check' : 'circle'}
                size={20}
                color={
                  values.includes(option) ? colors.accent : colors.textMuted
                }
              />
              <Text
                color={colors.textPrimary}
                fontSize={15}
                layout={{ flex: 1 }}
              >
                {option}
              </Text>
            </Pressable>
          ))}
          <Button title="Done" onPress={() => setIsOpen(false)} />
        </View>
      )}
    </View>
  );
}

export default MultiSelect;
