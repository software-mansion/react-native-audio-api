import type { PropsWithChildren } from 'react';
import {
  ScrollView,
  ScrollViewContent,
  Text,
  useSafeAreaInsets,
} from 'nitro-ui-renderer';

import { colors, layout } from '../styles';

type TabScreenProps = PropsWithChildren<{
  title: string;
}>;

/** Root of a bottom-tab screen: a scroll view with a large title. */
function TabScreen({ title, children }: TabScreenProps) {
  const insets = useSafeAreaInsets();

  return (
    <ScrollView
      contentInsetAdjustmentBehavior="never"
      style={{ background: colors.background }}
    >
      <ScrollViewContent
        layout={{
          paddingTop: insets.top + layout.spacing,
          paddingBottom: insets.bottom + layout.spacing * 3,
          paddingHorizontal: layout.screenPadding,
        }}
      >
        <Text
          fontSize={34}
          fontWeight="bold"
          color={colors.textPrimary}
          layout={{ marginHorizontal: 4, marginBottom: 20 }}
        >
          {title}
        </Text>
        {children}
      </ScrollViewContent>
    </ScrollView>
  );
}

export default TabScreen;
