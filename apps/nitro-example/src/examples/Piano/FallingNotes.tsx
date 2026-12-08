import { memo, useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { colors } from '../../styles';
import type { KeyboardScroll } from './keyboardScroll';
import { blackKeyWidth, pianoKeys, whiteKeyWidth } from './keys';
import type { ScoreNote } from './usePianoDevApi';

/** Falling speed in points per second: how far ahead of time a note appears. */
const fallSpeed = 210;
const barRadius = 5;
const middleC = 60;
const upcomingOpacity = 0.85;

const handColors = {
  left: colors.blue,
  right: colors.accent,
};

interface Bar {
  x: number;
  width: number;
  height: number;
  start: number;
  end: number;
  color: string;
}

interface MountedBar {
  view: ViewRef;
  isSounding: boolean;
}

interface BarViewProps {
  bar: Bar;
  index: number;
  onMount: (index: number, view: ViewRef | null) => void;
}

/**
 * One bar, mounted just above the visible area; the frame loop moves it from
 * there, so it never re-renders.
 */
const BarView = memo(function BarView({ bar, index, onMount }: BarViewProps) {
  return (
    <View
      ref={(view) => onMount(index, view)}
      layout={{
        position: 'absolute',
        left: 0,
        top: 0,
        width: bar.width,
        height: bar.height,
      }}
      style={{
        background: bar.color,
        cornerRadius: Math.min(barRadius, bar.height / 2),
        opacity: upcomingOpacity,
        translateY: -bar.height,
      }}
    />
  );
});

interface FallingNotesProps {
  score: ScoreNote[];
  /** Score time in seconds. */
  elapsed: () => number;
  scroll: KeyboardScroll;
}

/**
 * Synthesia-style bars falling onto the keys while the app plays a score. A bar
 * reaches the bottom edge, the top of the keyboard, the moment its note starts,
 * and its length is the note's duration. Bars follow the keyboard's scroll
 * offset, so they stay above their keys.
 *
 * Each bar is a view, mounted while it can be on screen and moved every frame
 * through its ref.
 */
function FallingNotes({ score, elapsed, scroll }: FallingNotesProps) {
  const area = useRef<ViewRef>(null);
  const mountedBars = useRef(new Map<number, MountedBar>());
  /** Indices into `bars` that are mounted: `first` up to, not including, `end`. */
  const [mounted, setMounted] = useState({ first: 0, end: 0 });

  const bars = useMemo(() => {
    const keyByMidi = new Map(pianoKeys.map((key) => [key.midi, key]));

    return score
      .flatMap((note): Bar[] => {
        const key = keyByMidi.get(note.midi);
        if (!key) {
          return [];
        }

        const width = key.isBlack ? blackKeyWidth - 4 : whiteKeyWidth - 6;
        const keyWidth = key.isBlack ? blackKeyWidth : whiteKeyWidth - 1.5;
        const hand = note.hand ?? (note.midi >= middleC ? 'right' : 'left');

        return [
          {
            x: key.x + (keyWidth - width) / 2,
            width,
            height: note.duration * fallSpeed,
            start: note.time,
            end: note.time + note.duration,
            color: handColors[hand],
          },
        ];
      })
      .sort((a, b) => a.start - b.start);
  }, [score]);

  const onBarMount = useCallback((index: number, view: ViewRef | null) => {
    if (view) {
      view.opacity = upcomingOpacity;
      mountedBars.current.set(index, { view, isSounding: false });
    } else {
      mountedBars.current.delete(index);
    }
  }, []);

  useEffect(() => {
    let frame = 0;
    let first = 0;
    let end = 0;
    setMounted({ first, end });

    const draw = () => {
      frame = requestAnimationFrame(draw);

      const height = area.current?.getFrame().height ?? 0;
      if (height === 0) {
        return;
      }
      const now = elapsed();
      const lookAhead = height / fallSpeed;

      const previousFirst = first;
      const previousEnd = end;
      while (end < bars.length && bars[end].start <= now + lookAhead) {
        end += 1;
      }
      // A finished bar behind one that still sounds stays mounted, below the
      // visible area.
      while (first < end && bars[first].end < now) {
        first += 1;
      }
      if (first !== previousFirst || end !== previousEnd) {
        setMounted({ first, end });
      }

      const scrollOffset = scroll.offset;
      mountedBars.current.forEach((mountedBar, index) => {
        const bar = bars[index];
        const top = height - (bar.end - now) * fallSpeed;
        mountedBar.view.setTranslation(bar.x - scrollOffset, top, 0);

        const isSounding = bar.start <= now;
        if (isSounding !== mountedBar.isSounding) {
          mountedBar.isSounding = isSounding;
          mountedBar.view.opacity = isSounding ? 1 : upcomingOpacity;
        }
      });
    };
    frame = requestAnimationFrame(draw);

    return () => cancelAnimationFrame(frame);
  }, [bars, elapsed, scroll]);

  return (
    <View
      ref={area}
      isUserInteractionEnabled={false}
      layout={{
        position: 'absolute',
        top: 0,
        right: 0,
        bottom: 0,
        left: 0,
        overflow: 'hidden',
      }}
    >
      {bars.slice(mounted.first, mounted.end).map((bar, offset) => (
        <BarView
          key={mounted.first + offset}
          bar={bar}
          index={mounted.first + offset}
          onMount={onBarMount}
        />
      ))}
    </View>
  );
}

export default FallingNotes;
