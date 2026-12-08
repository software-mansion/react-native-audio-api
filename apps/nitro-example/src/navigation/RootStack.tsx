import type { FC } from 'react';
import { createStackNavigator } from 'nitro-ui-navigation';
import type { StackNavigationProp } from 'nitro-ui-navigation';

import { demos } from '../demos';
import type { DemoKey } from '../demos';
import { Examples } from '../examples';
import type { ExampleKey } from '../examples';
import { otherScreens } from '../other';
import { colors } from '../styles';
import MainTabsNavigator from './MainTabs';

export type RootStackParamList = {
  MainTabs: undefined;
  /** `url` and `name` prefill the conductor's address and the player's name. */
  Orchestra: { url?: string; name?: string } | undefined;
} & Record<Exclude<ExampleKey | DemoKey, 'Orchestra'>, undefined>;

export type RootNavigation = StackNavigationProp<RootStackParamList>;

const RootStack = createStackNavigator<RootStackParamList>();

interface DetailScreen {
  key: ExampleKey | DemoKey;
  title: string;
  screen: FC;
  headerShown?: boolean;
}

const detailScreens: DetailScreen[] = [...Examples, ...otherScreens, ...demos];

function RootStackNavigator() {
  return (
    <RootStack.Navigator
      screenOptions={{ headerTintColor: colors.textPrimary }}
    >
      <RootStack.Screen
        name="MainTabs"
        component={MainTabsNavigator}
        options={{ headerShown: false }}
      />
      {detailScreens.map((item) => (
        <RootStack.Screen
          key={item.key}
          name={item.key}
          component={item.screen}
          options={{ title: item.title, headerShown: item.headerShown ?? true }}
        />
      ))}
    </RootStack.Navigator>
  );
}

export default RootStackNavigator;
