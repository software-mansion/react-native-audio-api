import { NavigationContainer } from 'nitro-ui-navigation';

import RootStackNavigator from './navigation/RootStack';

export function App() {
  return (
    <NavigationContainer>
      <RootStackNavigator />
    </NavigationContainer>
  );
}
