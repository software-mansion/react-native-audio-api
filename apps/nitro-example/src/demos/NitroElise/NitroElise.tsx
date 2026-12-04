import { useLayoutEffect, useState } from 'react';

import { backdrop } from './backdrop';
import { Band } from './game/Band';
import Game from './game/Game';
import type { Match } from './game/Match';
import type { Song } from './game/songs';
import Menu from './Menu';
import Results from './Results';

interface GameScreenProps {
  song: Song;
  isAutoplay: boolean;
  band: Band;
  onQuit: () => void;
}

/**
 * The game, then its results.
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

interface Round {
  song: Song;
  isAutoplay: boolean;
}

/**
 * The rhythm game this app began as: a menu, then a round. The shader backdrop
 * is drawn behind the app's root view, so it is shown only while this screen
 * is open.
 */
function NitroElise() {
  const [band] = useState(() => new Band());
  const [round, setRound] = useState<Round | null>(null);

  // Before the first frame is shown, so the menu never appears without it.
  useLayoutEffect(() => {
    backdrop.attach();
    setMenuMood();
    return () => backdrop.detach();
  }, []);

  const quitRound = () => {
    setRound(null);
    setMenuMood();
  };

  return round ? (
    <GameScreen {...round} band={band} onQuit={quitRound} />
  ) : (
    <Menu onPlay={(song, isAutoplay) => setRound({ song, isAutoplay })} />
  );
}

export default NitroElise;
