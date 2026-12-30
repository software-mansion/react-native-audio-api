import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  GestureRecognizerState,
  PanGestureRecognizer,
  useSafeAreaInsets,
  View,
} from 'nitro-ui-renderer';
import type { Point } from 'nitro-ui-renderer';

import { CloseButton } from '../ui/CloseButton';
import { useHold, useLatest, useTap } from '../ui/gestures';
import { Label } from '../ui/Label';
import { Fly } from '../ui/motion';
import { globe } from './renderer';
import { Microphone } from './Microphone';
import { flightSeconds, MusicBox, walkSeconds } from './MusicBox';
import { Readout } from './Readout';
import { planTour, tourSeconds } from './tour';
import { arrivalAngle } from './village';
import { tuneVoice } from './voice';

/** How hard a tap shakes the globe, 0–1. */
const tapStrength = 0.6;
/** Radians walked around the village per point dragged. */
const dragSpeed = 0.004;
/** iOS calls it a drag after 10 points; a tap on a phone held in one hand slips further. */
const tapSlop = 24;
const fullTurn = 2 * Math.PI;
/** How far the head turns in the house: almost to the door behind it. */
const maxHeadTurn = 2.6;
/** Time constant of the listener's way into the house and back. */
const walkFollowSeconds = 0.8;

type Place = 'outside' | 'village' | 'house';

/** How far along singing to the globe is. */
type Singing = 'no' | 'allowed' | 'denied' | 'listening' | 'unheard' | 'learnt';

const singingHints: Record<Singing, string> = {
  no: 'Shake me, or hold me and sing a note',
  allowed: 'Now hold me and sing a note',
  denied: 'Allow the microphone in Settings to sing',
  listening: 'Sing “aah”…',
  unheard: 'I didn’t catch a note. Hold me and try again',
  learnt: 'Step inside: the carollers sing like you',
};

const wayOut: Record<Place, string> = {
  outside: 'Step inside',
  village: 'Step out',
  house: 'Back to the village',
};

function Button({ title, onPress }: { title: string; onPress: () => void }) {
  return (
    <View
      gestureRecognizers={useTap(onPress)}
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
        {title}
      </Label>
    </View>
  );
}

export default function Globe({ onQuit }: { onQuit: () => void }) {
  const insets = useSafeAreaInsets();
  const box = useRef<MusicBox>(null);
  const [isPlaying, setIsPlaying] = useState(false);
  const [place, setPlace] = useState<Place>('outside');
  const [hasLooked, setHasLooked] = useState(false);
  const [hasTouched, setHasTouched] = useState(false);
  const [isCounting, setIsCounting] = useState(false);
  const [singing, setSinging] = useState<Singing>('no');
  const microphone = useRef<Microphone>(null);
  /** Ends the recording that is under way. */
  const release = useRef<(() => void) | null>(null);
  /** Where the camera is on its way around the village. */
  const angle = useRef(0);
  const head = useRef(0);
  const arrivesAt = useRef(0);
  const dragStart = useRef(0);
  /** Where the finger was when its slip became a drag. */
  const dragFrom = useRef<number | null>(null);
  const [isTouring, setIsTouring] = useState(false);
  const tour = useRef(0);
  useEffect(() => () => clearInterval(tour.current), []);

  useEffect(() => {
    const musicBox = new MusicBox({
      onChime: (pitch, delay) => globe?.chime(pitch, delay),
      onSing: (delay) => globe?.sing(delay),
      onToll: (delay) => globe?.toll(delay),
      onSpeed: (speed) => {
        globe?.setSpeed(speed);
        setIsPlaying(speed > 0);
      },
      onLaunch: (delay, target) => globe?.launch(delay, target),
    });
    box.current = musicBox;
    globe?.setOnShake((strength) => musicBox.wind(strength));
    musicBox.start().catch(console.error);
    return () => {
      globe?.setOnShake(undefined);
      musicBox.close();
      box.current = null;
      microphone.current?.close();
      microphone.current = null;
      release.current?.();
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
    if (part === 'sky') {
      box.current?.launch();
      return;
    }
    if (part === 'door') {
      setIndoors(true);
    } else if (part === 'church') {
      ringChurch();
    } else {
      shake();
    }
  };

  /**
   * Hears a note for as long as the glass is held, and teaches it to the
   * carollers.
   */
  const listen = async () => {
    if (place !== 'outside' || release.current || isTouring) return;
    const released = new Promise<void>((resolve) => {
      release.current = resolve;
    });
    const mic = (microphone.current ??= new Microphone());
    try {
      const { isAllowed, hasAsked } = await mic.isAllowed();
      if (!isAllowed || hasAsked) {
        // The question took the finger off the glass.
        setSinging(isAllowed ? 'allowed' : 'denied');
        return;
      }
      box.current?.hush(true);
      await mic.start((level) => globe?.stir(level * 0.5));
      setSinging('listening');
      await released;
      // The screen has closed, and the microphone with it.
      if (microphone.current !== mic) return;
      const { samples, sampleRate } = await mic.stop();
      const voice = tuneVoice(samples, sampleRate);
      setSinging(voice ? 'learnt' : 'unheard');
      if (!voice) return;
      box.current?.setVoice(voice, sampleRate);
      box.current?.wind(1);
    } catch (error) {
      console.error(error);
      setSinging('unheard');
    } finally {
      release.current = null;
      box.current?.hush(false);
    }
  };

  const holdGestures = useHold(
    () => {
      listen().catch(console.error);
    },
    () => release.current?.()
  );

  const ringChurch = () => {
    box.current?.ring();
    box.current?.dropSnow(globe?.shakeRoof() ?? []);
  };

  const touch = () => {
    if (isTouring) return;
    if (place === 'outside') shake();
    else if (place === 'village') touchVillage();
  };
  const touchGestures = useTap(touch);

  const stopTour = () => {
    clearInterval(tour.current);
    setIsTouring(false);
  };

  const startTour = () => {
    setIsTouring(true);
    const play = planTour({
      shake,
      stepInside: () => setInside(true),
      playFor: (seconds) => box.current?.playFor(seconds),
      look,
      enterHouse: () => setIndoors(true),
      turnHead,
      leaveHouse: (to) => {
        angle.current = to;
        setIndoors(false);
      },
      ringBell: ringChurch,
      untilBeat: (seconds) => box.current?.untilBeat(seconds) ?? seconds,
      launch: (burstsIn, target) => box.current?.launch(burstsIn, target),
    });
    const start = performance.now();
    clearInterval(tour.current);
    tour.current = setInterval(() => {
      const at = (performance.now() - start) / 1000;
      play(at);
      if (at > tourSeconds + 1) stopTour();
    }, 8);
  };

  const goOn = () => {
    stopTour();
    if (place === 'house') setIndoors(false);
    else setInside(place === 'outside');
  };

  const countGestures = useTap(() => setIsCounting(!isCounting));
  const countVoices = useCallback(() => box.current?.voicesPlaying ?? 0, []);

  const latestDrag = useLatest(
    ({ state }: PanGestureRecognizer, { x, y }: Point) => {
      if (isTouring) return;
      if (state === GestureRecognizerState.Began) dragFrom.current = null;
      if (dragFrom.current === null) {
        if (Math.hypot(x, y) < tapSlop) {
          if (state === GestureRecognizerState.Ended) touch();
          return;
        }
        dragFrom.current = x;
        dragStart.current = place === 'house' ? head.current : angle.current;
        if (place !== 'outside') setHasLooked(true);
      }
      const turned = (x - dragFrom.current) * dragSpeed;
      if (place === 'house') turnHead(dragStart.current - turned);
      else if (place === 'village') look(dragStart.current + turned);
    }
  );
  const dragGestures = useMemo(() => {
    const gesture = new PanGestureRecognizer();
    gesture.onPan = (recognizer, view) =>
      latestDrag.current(recognizer, recognizer.translation(view));
    return [gesture];
  }, [latestDrag]);
  useEffect(
    () => () => dragGestures.forEach((gesture) => gesture.dispose()),
    [dragGestures]
  );
  const surfaceGestures = useMemo(
    () => [...touchGestures, ...holdGestures, ...dragGestures],
    [touchGestures, holdGestures, dragGestures]
  );

  const villageHint = !hasLooked
    ? 'Drag to look around'
    : !hasTouched
      ? 'Tap the sky, the church or the red door'
      : '';
  const isSinging = singing !== 'no';
  const outsideHint = isPlaying && !isSinging ? '' : singingHints[singing];
  const hints: Record<Place, string> = {
    outside: outsideHint,
    village: villageHint,
    house: '',
  };
  const hint = isTouring ? '' : hints[place];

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
        <View layout={{ flexDirection: 'row', gap: 10 }}>
          <Button title={wayOut[place]} onPress={goOn} />
          {place === 'outside' && !isTouring && (
            <Button title="Auto tour" onPress={startTour} />
          )}
        </View>
        <View
          gestureRecognizers={countGestures}
          layout={{ paddingHorizontal: 20, paddingVertical: 6 }}
        >
          {isCounting ? (
            <Readout countVoices={countVoices} />
          ) : (
            <Label
              fontSize={13}
              fontWeight="semibold"
              color="rgba(255,255,255,0.55)"
            >
              nitro-audio-api
            </Label>
          )}
        </View>
      </View>

      <CloseButton onPress={onQuit} />
    </View>
  );
}
