import { Children } from 'react';
import type { PropsWithChildren } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { colors, layout } from '../styles';

type ListSectionProps = PropsWithChildren<{
  title?: string;
  /** Where row separators start; defaults to past the 30 pt row badge. */
  separatorInset?: number;
}>;

const rowInset = 12;
const badgeSize = 30;
const badgeGap = 12;
const badgedSeparatorInset = rowInset + badgeSize + badgeGap;
const hairline = 0.5;

/**
 * An inset grouped section (iOS Settings style). The header is inset by the
 * group's corner radius so it lines up with where the rounded corner ends.
 * Separators start past the 30 pt row badge, aligned with the row titles.
 */
function ListSection({
  title,
  separatorInset = badgedSeparatorInset,
  children,
}: ListSectionProps) {
  const rows = Children.toArray(children);

  return (
    <View layout={{ marginBottom: 24 }}>
      {!!title && (
        <Text
          fontSize={13}
          fontWeight="semibold"
          color={colors.textMuted}
          layout={{ paddingHorizontal: layout.cardRadius, marginBottom: 8 }}
        >
          {title.toUpperCase()}
        </Text>
      )}
      <View
        layout={{ overflow: 'hidden' }}
        style={{ cornerRadius: layout.cardRadius, background: colors.surface }}
      >
        {rows.flatMap((row, index) =>
          index === 0
            ? [row]
            : [
                <View
                  key={`separator-${index}`}
                  layout={{ height: hairline, marginLeft: separatorInset }}
                  style={{ background: colors.track }}
                />,
                row,
              ]
        )}
      </View>
    </View>
  );
}

export default ListSection;
