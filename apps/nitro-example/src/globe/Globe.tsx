import { useEffect, useMemo, useRef, useState } from 'react';
import {
  GestureRecognizerState,
  PanGestureRecognizer,
  useSafeAreaInsets,
  View,
} from 'nitro-ui-renderer';

import { CloseButton } from '../ui/CloseButton';
import { useLatest, useTap } from '../ui/gestures';
import { Label } from '../ui/Label';
import { Fly } from '../ui/motion';
import { globe } from './renderer';
import { flightSeconds, MusicBox, walkSeconds } from './MusicBox';
import { arrivalAngle } from './village';

/** How hard a tap shakes the globe, 0–1. */
const tapStrength = 0.6;
/** Radians walked around the village per point dragged. */
const dragSpeed = 0.006;
const fullTurn = 2 * Math.PI;
/** How far the head turns in the house: almost to the door behind it. */
const maxHeadTurn = 2.6;
/** Time constant of the listener's way into the house and back. */
const walkFollowSeconds = 0.8;

type Place = 'outside' | 'village' | 'house';

const wayOut: Record<Place, string> = {
  outside: 'Step inside',
  village: 'Step out',
  house: 'Back to the village',
};

export default function Globe({ onQuit }: { onQuit: () => void }) {
  const insets = useSafeAreaInsets();
  const box = useRef<MusicBox>(null);
  const [isPlaying, setIsPlaying] = useState(false);
  const [place, setPlace] = useState<Place>('outside');
  const [hasLooked, setHasLooked] = useState(false);
  const [hasTouched, setHasTouched] = useState(false);
  /** Where the camera is on its way around the village. */
  const angle = useRef(0);
  const head = useRef(0);
  const arrivesAt = useRef(0);
  const dragStart = useRef(0);

  useEffect(() => {
    const musicBox = new MusicBox({
      onChime: (pitch, delay) => globe?.chime(pitch, delay),
      onSing: (delay) => globe?.sing(delay),
      onToll: (delay) => globe?.toll(delay),
      onSpeed: (speed) => {
        globe?.setSpeed(speed);
        setIsPlaying(speed > 0);
      },
    });
    box.current = musicBox;
    globe?.setOnShake((strength) => musicBox.wind(strength));
    musicBox.start().catch(console.error);
    return () => {
      globe?.setOnShake(undefined);
      musicBox.close();
      box.current = null;
      // The native globe outlives this screen: its key must not still turn on the next visit.
      globe?.setSpeed(0);
      globe?.setIndoors(false);
      globe?.setInside(false);
      globe?.look(0);
    };
  }, []);

  const look = (to: number, seconds?: number) => {
    angle.current = to;
    globe?.look(to);
    box.current?.look(to, seconds);
  };

  const turnHead = (to: number, seconds?: number) => {
    head.current = Math.min(maxHeadTurn, Math.max(-maxHeadTurn, to));
    globe?.turnHead(head.current);
    box.current?.look(head.current, seconds);
  };

  /**
   * Starts a move of the camera, unless one is under way: the sound of a move
   * is scheduled for all of it, so it has to end before the next.
   */
  const depart = (to: Place, seconds: number) => {
    if (Date.now() < arrivesAt.current) return false;
    arrivesAt.current = Date.now() + seconds * 1000;
    setPlace(to);
    return true;
  };

  const setIndoors = (isIndoors: boolean) => {
    const seconds = walkSeconds[isIndoors ? 'in' : 'out'];
    if (!depart(isIndoors ? 'house' : 'village', seconds)) return;
    globe?.setIndoors(isIndoors);
    box.current?.setIndoors(isIndoors);
    if (isIndoors) turnHead(0, walkFollowSeconds);
    else look(angle.current, walkFollowSeconds);
  };

  const setInside = (isInside: boolean) => {
    const seconds = flightSeconds[isInside ? 'in' : 'out'];
    if (!depart(isInside ? 'village' : 'outside', seconds)) return;
    globe?.setInside(isInside);
    box.current?.setInside(isInside);
    // On the way out, back to the front without unwinding whole turns.
    look(
      isInside
        ? angle.current + arrivalAngle
        : Math.round(angle.current / fullTurn) * fullTurn
    );
  };

  const shake = () => {
    globe?.stir(tapStrength);
    box.current?.wind(tapStrength);
  };

  const touchVillage = () => {
    if (Date.now() < arrivesAt.current) return;
    const part = globe?.touchedPart() ?? 'snow';
    if (part !== 'snow') setHasTouched(true);
    if (part === 'door') {
      setIndoors(true);
    } else if (part === 'church') {
      box.current?.ring();
      box.current?.dropSnow(globe?.shakeRoof() ?? []);
    } else {
      shake();
    }
  };

  const touchGestures = useTap(() => {
    if (place === 'outside') shake();
    else if (place === 'village') touchVillage();
  });

  const wayGestures = useTap(() => {
    if (place === 'house') setIndoors(false);
    else setInside(place === 'outside');
  });

  const latestDrag = useLatest(
    (recognizer: PanGestureRecognizer, x: number) => {
      if (place === 'outside') return;
      const isIndoors = place === 'house';
      if (recognizer.state === GestureRecognizerState.Began) {
        dragStart.current = isIndoors ? head.current : angle.current;
        setHasLooked(true);
      }
      if (isIndoors) turnHead(dragStart.current - x * dragSpeed);
      else look(dragStart.current + x * dragSpeed);
    }
  );
  const dragGestures = useMemo(() => {
    const gesture = new PanGestureRecognizer();
    gesture.onPan = (recognizer, view) =>
      latestDrag.current(recognizer, recognizer.translation(view).x);
    return [gesture];
  }, [latestDrag]);
  useEffect(
    () => () => dragGestures.forEach((gesture) => gesture.dispose()),
    [dragGestures]
  );
  const surfaceGestures = useMemo(
    () => [...touchGestures, ...dragGestures],
    [touchGestures, dragGestures]
  );

  const villageHint = !hasLooked
    ? 'Drag to look around'
    : !hasTouched
      ? 'Tap the church or the red door'
      : '';
  const hint =
    place === 'village'
      ? villageHint
      : place === 'house' || isPlaying
        ? ''
        : 'Shake me';

  return (
    <View layout={{ flex: 1 }}>
      <View gestureRecognizers={surfaceGestures} layout={{ flex: 1 }} />

      <View
        layout={{
          position: 'absolute',
          left: 0,
          right: 0,
          bottom: insets.bottom + 20,
          alignItems: 'center',
          gap: 10,
        }}
      >
        <Fly key={hint} from={{ opacity: 0 }} duration={0.6}>
          <Label fontSize={18}>{hint || ' '}</Label>
        </Fly>
        <View
          gestureRecognizers={wayGestures}
          layout={{
            paddingHorizontal: 22,
            paddingVertical: 12,
            borderWidth: 1,
          }}
          style={{
            background: 'rgba(12,18,44,0.55)',
            borderColor: 'rgba(255,255,255,0.35)',
            cornerRadius: 23,
          }}
        >
          <Label fontSize={16} fontWeight="semibold">
            {wayOut[place]}
          </Label>
        </View>
        <Label
          fontSize={13}
          fontWeight="semibold"
          color="rgba(255,255,255,0.55)"
        >
          nitro-audio-api
        </Label>
      </View>

      <CloseButton onPress={onQuit} />
    </View>
  );
}
