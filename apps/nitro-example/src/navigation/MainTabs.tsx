import { createBottomTabNavigator } from 'nitro-ui-navigation';

import gaugeIcon from '../../assets/icons/tabs/gauge.svg';
import listCheckIcon from '../../assets/icons/tabs/list-check.svg';
import wavesIcon from '../../assets/icons/tabs/waves.svg';
import { exampleCategories, Examples } from '../examples';
import { otherScreens } from '../other';
import DemoList from '../screens/DemoList';
import ExampleList, { type ExampleListSection } from '../screens/ExampleList';
import { colors } from '../styles';

type MainTabsParamList = {
  Tests: undefined;
  DemoApps: undefined;
  Other: undefined;
};

const MainTabs = createBottomTabNavigator<MainTabsParamList>();

const testsSections: ExampleListSection[] = exampleCategories.map(
  (category) => ({
    key: category.key,
    title: category.title,
    color: category.color,
    examples: Examples.filter((example) => example.category === category.key),
  })
);

const otherSections: ExampleListSection[] = [
  { key: 'other', color: colors.navy, examples: otherScreens },
];

const TestsTab = () => <ExampleList title="Tests" sections={testsSections} />;
const OtherTab = () => <ExampleList title="Other" sections={otherSections} />;

function MainTabsNavigator() {
  return (
    <MainTabs.Navigator>
      <MainTabs.Screen
        name="Tests"
        component={TestsTab}
        options={{ title: 'Tests', tabBarIcon: listCheckIcon }}
      />
      <MainTabs.Screen
        name="DemoApps"
        component={DemoList}
        options={{ title: 'Demo Apps', tabBarIcon: gaugeIcon }}
      />
      <MainTabs.Screen
        name="Other"
        component={OtherTab}
        options={{ title: 'Other', tabBarIcon: wavesIcon }}
      />
    </MainTabs.Navigator>
  );
}

export default MainTabsNavigator;
