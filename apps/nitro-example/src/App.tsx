import { useEffect, useState } from 'react';
import { createStackNavigator, NavigationContainer } from 'nitro-ui-navigation';

import { backdrop } from './backdrop';
import { Band } from './game/Band';
import Game from './game/Game';
import type { Match } from './game/Match';
import type { Song } from './game/songs';
import Globe from './globe/Globe';
import { globe } from './globe/renderer';
import Home from './Home';
import Menu from './Menu';
import Results from './Results';
import Stress from './stress/Stress';

type Screens = {
  Home: undefined;
  Menu: undefined;
  Game: { song: Song; isAutoplay: boolean };
  Globe: undefined;
  Stress: undefined;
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

/**
 * Longer than the way back to a plain screen, which covers the picture
 * meanwhile.
 */
const removalDelayMs = 600;
let removal = 0;

function removePictures() {
  globe?.detach();
  backdrop.detach();
}

/**
 * Puts the focused screen's picture behind the app: the shader for Nitro Elise,
 * the globe for its own screen, and nothing for the plain ones. Both cover the
 * whole window, so the other one is removed first.
 */
function showBehind(screen: keyof Screens) {
  clearTimeout(removal);
  if (screen === 'Globe') {
    backdrop.detach();
    globe?.attach();
  } else if (screen === 'Menu' || screen === 'Game') {
    globe?.detach();
    backdrop.attach();
    if (screen === 'Menu') backdrop.setMood(0.45, 0.62, 0);
  } else {
    removal = setTimeout(removePictures, removalDelayMs);
  }
}

export function App() {
  const [band] = useState(() => new Band());
  const [front, setFront] = useState<keyof Screens>('Home');

  useEffect(
    () => () => {
      clearTimeout(removal);
      removePictures();
    },
    []
  );

  return (
    <NavigationContainer>
      <Stack.Navigator
        screenOptions={{ headerShown: false }}
        screenListeners={({ route }) => ({
          focus: () => {
            showBehind(route.name);
            setFront(route.name);
          },
        })}
      >
        <Stack.Screen name="Home">
          {({ navigation }) => (
            <Home
              isLeaving={front !== 'Home' && front !== 'Stress'}
              onOpenElise={() => navigation.navigate('Menu')}
              onOpenGlobe={globe ? () => navigation.navigate('Globe') : null}
              onOpenStress={() => navigation.navigate('Stress')}
            />
          )}
        </Stack.Screen>
        <Stack.Screen name="Menu">
          {({ navigation }) => (
            <Menu
              onPlay={(song, isAutoplay) =>
                navigation.navigate('Game', { song, isAutoplay })
              }
              onQuit={navigation.goBack}
            />
          )}
        </Stack.Screen>
        <Stack.Screen name="Game">
          {({ navigation, route: { params } }) => (
            <GameScreen {...params} band={band} onQuit={navigation.goBack} />
          )}
        </Stack.Screen>
        <Stack.Screen name="Globe">
          {({ navigation }) => <Globe onQuit={navigation.goBack} />}
        </Stack.Screen>
        <Stack.Screen name="Stress">
          {({ navigation }) => <Stress onQuit={navigation.goBack} />}
        </Stack.Screen>
      </Stack.Navigator>
    </NavigationContainer>
  );
}
