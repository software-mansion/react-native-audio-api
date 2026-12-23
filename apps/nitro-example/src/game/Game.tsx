import {
  memo,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import { AnimationCurve, useSafeAreaInsets, View } from 'nitro-ui-renderer';

import { backdrop } from '../backdrop';
import { useLatest, usePress, useTap } from '../ui/gestures';
import { Label } from '../ui/Label';
import { Fly, fly } from '../ui/motion';
import type { ViewHandle } from '../ui/motion';
import { useWindowSize } from '../ui/useWindowSize';
import type { Band } from './Band';
import { BurstView, Shout } from './effects';
import type { Burst } from './effects';
import { Match } from './Match';
import type { Grade, TimedNote } from './Match';
import { laneCount, stepsPerBar } from './songs';
import type { Song } from './songs';

/** The combo at which the whole band plays. */
const fullBandCombo = 40;
const shouts: Record<number, string> = {
  10: 'GROOVY',
  25: 'ON FIRE',
  50: 'UNREAL',
  80: 'MAESTRO',
  110: 'IMMORTAL',
};
const gradeColors: Record<Grade, string> = {
  perfect: '#ffffff',
  great: '#8ff5ff',
  good: '#ffd98f',
};
const liveBursts = 6;
const gloomMs = 650;
/** How far the falling tiles may run off the audio clock, in seconds. */
const clockTolerance = 0.05;

interface TileProps {
  note: TimedNote;
  color: string;
  laneWidth: number;
  height: number;
  hitY: number;
  /** Points per second. */
  speed: number;
  band: Band;
  /** Changes when the audio clock stalled or jumped. */
  clockJumps: number;
}

const Tile = memo(
  ({
    note,
    color,
    laneWidth,
    height,
    hitY,
    speed,
    band,
    clockJumps,
  }: TileProps) => {
    const ref = useRef<ViewHandle>(null);
    useLayoutEffect(() => {
      // Placed by the audio clock as it appears and after each clock jump, then left to the
      // platform's animation.
      const start = (band.songTime - note.time) * speed;
      const end = height * 3;
      const duration = (end - start) / speed;
      const animation = fly(
        ref.current,
        { y: start },
        { y: end },
        { duration, curve: AnimationCurve.Linear }
      );
      return () => animation?.stopAnimation(true);
    }, [band, clockJumps, height, note, speed]);
    return (
      <View
        ref={ref}
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          left: note.lane * laneWidth + 5,
          top: hitY - height / 2,
          width: laneWidth - 10,
          height,
          borderWidth: 2,
        }}
        style={{
          background: {
            type: 'linear-gradient',
            colors: ['rgba(255,255,255,0.95)', color, 'rgba(20,8,48,0.85)'],
            start: { x: 0.2, y: 0 },
            end: { x: 0.8, y: 1 },
          },
          borderColor: 'rgba(255,255,255,0.85)',
          cornerRadius: 18,
          boxShadow: [{ offsetX: 0, offsetY: 0, blurRadius: 26, color }],
        }}
      />
    );
  }
);

function Lane({
  index,
  width,
  onTap,
}: {
  index: number;
  width: number;
  onTap: (lane: number) => void;
}) {
  const gestures = usePress(() => onTap(index));
  return (
    <View
      gestureRecognizers={gestures}
      layout={{
        position: 'absolute',
        left: index * width,
        top: 0,
        bottom: 0,
        width,
      }}
      style={{
        background:
          index % 2 === 0 ? 'rgba(255,255,255,0.035)' : 'rgba(0,0,0,0.06)',
      }}
    />
  );
}

interface GameProps {
  song: Song;
  band: Band;
  /** Plays every note by itself, perfectly. */
  isAutoplay: boolean;
  onFinish: (match: Match) => void;
  onQuit: () => void;
}

export default function Game({
  song,
  band,
  isAutoplay,
  onFinish,
  onQuit,
}: GameProps) {
  const { width, height } = useWindowSize();
  const insets = useSafeAreaInsets();
  const board = useRef<ViewHandle>(null);

  const laneWidth = width / laneCount;
  const tileHeight = laneWidth * 1.2;
  const hitY = height * 0.77;
  const stepSeconds = 30 / song.bpm;
  /** A tile is on screen for one bar before it is due. */
  const fallSeconds = stepsPerBar * stepSeconds;
  const speed = (hitY + tileHeight) / fallSeconds;

  const match = useMemo(
    () =>
      new Match(
        song.notes.map((note, id) => ({
          ...note,
          id,
          time: note.step * stepSeconds,
        }))
      ),
    [song, stepSeconds]
  );
  const [tiles, setTiles] = useState<readonly TimedNote[]>([]);
  const [bursts, setBursts] = useState<readonly Burst[]>([]);
  const [clockJumps, setClockJumps] = useState(0);
  const gloomTimer = useRef(0);

  const setMood = (gloom: number) => {
    const heat = Math.min(1, match.combo / fullBandCombo);
    band.setIntensity(heat);
    backdrop.setMood(0.35 + 0.6 * heat, song.hue + match.combo * 0.0035, gloom);
  };

  const expire = (time: number) => {
    const missed = match.expire(time);
    if (missed.length === 0) return;
    band.muffle();
    setMood(1);
    clearTimeout(gloomTimer.current);
    gloomTimer.current = setTimeout(() => setMood(0), gloomMs);
    setTiles((current) => current.filter((note) => !missed.includes(note)));
  };

  const tap = (lane: number, time = band.songTime) => {
    // A miss since the last frame has to break the combo first.
    expire(time);
    const hit = match.tap(lane, time);
    if (!hit) return;

    const { note, grade } = hit;
    band.playNote(note.midi);
    const x = (lane + 0.5) * laneWidth;
    const y = hitY + (time - note.time) * speed;
    backdrop.ripple(x / width, y / height, grade === 'perfect' ? 1 : 0.6);
    const tilt = (lane - (laneCount - 1) / 2) * 0.9;
    fly(
      board.current,
      { rotate: tilt, scale: 1.02 },
      {},
      { duration: 0.4, damping: 0.45 }
    );
    setTiles((current) => current.filter(({ id }) => id !== note.id));
    setBursts((current) => [
      ...current.slice(1 - liveBursts),
      { id: note.id, x, y, color: song.colors[lane], grade },
    ]);
    setMood(0);
  };

  const actions = useLatest({ tap, expire, onFinish });

  useEffect(() => {
    const endTime = song.harmony.length * stepsPerBar * stepSeconds + 0.6;
    let frame = 0;
    let nextNote = 0;
    let lastBeat = -1;
    let clockOffset = 0;

    const loop = () => {
      const time = band.songTime;
      // An interruption stops the audio clock, but not the platform's animations.
      const offset = performance.now() / 1000 - time;
      if (Math.abs(offset - clockOffset) > clockTolerance) {
        clockOffset = offset;
        setClockJumps((count) => count + 1);
      }

      const firstNew = nextNote;
      while (
        nextNote < match.notes.length &&
        match.notes[nextNote].time - time < fallSeconds
      ) {
        nextNote += 1;
      }
      if (nextNote > firstNew) {
        const appearing = match.notes.slice(firstNew, nextNote);
        setTiles((current) => [...current, ...appearing]);
      }

      if (isAutoplay) {
        // At the note's own time: a late frame must not cost the grade.
        match
          .due(time)
          .forEach((note) => actions.current.tap(note.lane, note.time));
      }
      actions.current.expire(time);

      const beat = Math.floor(time / (stepSeconds * 2));
      if (beat > lastBeat) {
        lastBeat = beat;
        backdrop.pulse(beat % 4 === 0 ? 0.9 : 0.5);
      }

      if (time > endTime) {
        actions.current.onFinish(match);
        return;
      }
      frame = requestAnimationFrame(loop);
    };

    let hasLeft = false;
    band.start(song).then(() => {
      if (hasLeft) band.stop();
      else frame = requestAnimationFrame(loop);
    }, console.error);
    return () => {
      hasLeft = true;
      cancelAnimationFrame(frame);
      clearTimeout(gloomTimer.current);
      band.stop();
    };
  }, [actions, band, fallSeconds, isAutoplay, match, song, stepSeconds]);

  const quitGestures = useTap(onQuit);
  const last = bursts.at(-1);
  const shout = last && shouts[match.combo];

  return (
    <View layout={{ flex: 1 }}>
      <View
        ref={board}
        layout={{ position: 'absolute', left: 0, top: 0, width, height }}
      >
        {song.colors.map((color, lane) => (
          <Lane key={color} index={lane} width={laneWidth} onTap={tap} />
        ))}
        <View
          isUserInteractionEnabled={false}
          layout={{
            position: 'absolute',
            left: 0,
            right: 0,
            top: hitY - 2,
            height: 4,
          }}
          style={{
            background: '#ffffff',
            boxShadow: [
              { offsetX: 0, offsetY: 0, blurRadius: 22, color: song.colors[1] },
            ],
          }}
        />
        {tiles.map((note) => (
          <Tile
            key={note.id}
            note={note}
            color={song.colors[note.lane]}
            laneWidth={laneWidth}
            height={tileHeight}
            hitY={hitY}
            speed={speed}
            band={band}
            clockJumps={clockJumps}
          />
        ))}
        {bursts.map((burst) => (
          <BurstView
            key={burst.id}
            {...burst}
            laneWidth={laneWidth}
            tileHeight={tileHeight}
          />
        ))}
      </View>

      <View
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          left: 0,
          right: 0,
          top: insets.top + 8,
          alignItems: 'center',
        }}
      >
        <Label fontSize={22}>{`${match.score}`}</Label>
        {match.combo > 1 && last && (
          <Fly key={last.id} from={{ scale: 1.5 }} duration={0.3} damping={0.5}>
            <Label fontSize={76} textAlign="center">{`${match.combo}`}</Label>
            <Label
              fontSize={15}
              textAlign="center"
              color={gradeColors[last.grade]}
            >
              {match.multiplier > 1
                ? `${last.grade.toUpperCase()}  ×${match.multiplier}`
                : last.grade.toUpperCase()}
            </Label>
          </Fly>
        )}
      </View>
      {shout && <Shout key={shout} text={shout} color={last.color} />}

      <View
        gestureRecognizers={quitGestures}
        layout={{ position: 'absolute', left: 8, top: insets.top, padding: 12 }}
      >
        <Label fontSize={20} color="rgba(255,255,255,0.6)">
          ✕
        </Label>
      </View>
    </View>
  );
}
