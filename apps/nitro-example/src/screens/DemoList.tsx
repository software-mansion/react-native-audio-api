import { Text } from 'nitro-ui-renderer';
import { useNavigation } from 'nitro-ui-navigation';

import { IconBadge } from '../components';
import { demos } from '../demos';
import type { RootNavigation } from '../navigation/RootStack';
import { colors, layout } from '../styles';
import { Pressable } from '../ui/Pressable';
import TabScreen from './TabScreen';

function DemoList() {
  const navigation = useNavigation<RootNavigation>();

  return (
    <TabScreen title="Demo Apps">
      {demos.map((demo) => (
        <Pressable
          key={demo.key}
          onPress={() => navigation.navigate(demo.key)}
          layout={{ padding: layout.screenPadding, marginBottom: 12 }}
          style={{ cornerRadius: layout.cardRadius, background: colors.surface }}
        >
          <IconBadge icon={demo.icon} color={demo.color} size={40} />
          <Text
            fontSize={20}
            fontWeight="bold"
            color={colors.textPrimary}
            layout={{ marginTop: 12 }}
          >
            {demo.title}
          </Text>
          <Text
            fontSize={15}
            lineHeight={20}
            color={colors.textSecondary}
            layout={{ marginTop: 4 }}
          >
            {demo.subtitle}
          </Text>
        </Pressable>
      ))}
    </TabScreen>
  );
}

export default DemoList;
