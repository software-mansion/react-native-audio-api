import { useLayoutEffect, useState } from 'react';
import { createStackNavigator, NavigationContainer } from 'nitro-ui-navigation';

import { backdrop } from './backdrop';
import { Band } from './game/Band';
import Game from './game/Game';
import type { Match } from './game/Match';
import type { Song } from './game/songs';
import Menu from './Menu';
import Results from './Results';

type Screens = {
  Menu: undefined;
  Game: { song: Song; isAutoplay: boolean };
};

const Stack = createStackNavigator<Screens>();

interface GameScreenProps {
  song: Song;
  isAutoplay: boolean;
  band: Band;
  onQuit: () => void;
}

/**
 * The game, then its results. They share a screen because the stack's `replace`
 * also closes the new screen on iOS (nitro-ui-navigation 0.6.1).
 */
function GameScreen({ song, isAutoplay, band, onQuit }: GameScreenProps) {
  const [match, setMatch] = useState<Match | null>(null);
  return match ? (
    <Results
      song={song}
      match={match}
      onReplay={() => setMatch(null)}
      onMenu={onQuit}
    />
  ) : (
    <Game
      song={song}
      isAutoplay={isAutoplay}
      band={band}
      onFinish={setMatch}
      onQuit={onQuit}
    />
  );
}

const setMenuMood = () => backdrop.setMood(0.45, 0.62, 0);

export function App() {
  const [band] = useState(() => new Band());

  // Before the first frame is shown, so the menu never appears without it.
  useLayoutEffect(() => {
    backdrop.attach();
    setMenuMood();
    return () => backdrop.detach();
  }, []);

  return (
    <NavigationContainer>
      <Stack.Navigator
        screenOptions={{ headerShown: false }}
        screenListeners={{ focus: () => backdrop.attach() }}
      >
        <Stack.Screen name="Menu" listeners={{ focus: setMenuMood }}>
          {({ navigation }) => (
            <Menu
              onPlay={(song, isAutoplay) =>
                navigation.navigate('Game', { song, isAutoplay })
              }
            />
          )}
        </Stack.Screen>
        <Stack.Screen name="Game">
          {({ navigation, route: { params } }) => (
            <GameScreen {...params} band={band} onQuit={navigation.goBack} />
          )}
        </Stack.Screen>
      </Stack.Navigator>
    </NavigationContainer>
  );
}
