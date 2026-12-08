// What this phone plays, made readable on camera: a piano roll of its parts
// scrolling past a fixed playhead, with the notes it is sounding lit. Pitch
// runs up the screen one row per semitone, so leaps look like leaps.
import {
  memo,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import type { FC, RefObject } from 'react';
import { Text, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { colors, typography } from '../../styles';
import { useWindowSize } from '../../ui/useWindowSize';
import { noteName } from '../../utils/midi';
import {
  DRUM_PIECES,
  drumPieceFor,
} from '../../../../common-app/orchestra-server/drumKit';
import type { DrumPiece } from '../../../../common-app/orchestra-server/drumKit';
import type { NoteListener, PartNote } from './Scheduler';
import type { ScorePart } from './protocol';

const BEAT_WIDTH = 56;
const BEATS_PER_BAR = 4;
/** Where "now" sits, as a fraction of the roll's width. */
const PLAYHEAD_AT = 0.3;
const GUTTER_WIDTH = 52;
/** Labels keep this height however thin the rows get. */
const LABEL_HEIGHT = 12;
/** Even a staccato note stays lit long enough to be seen. */
const MIN_LIT_MS = 120;
const HAIRLINE_WIDTH = 0.5;

const PAST_OPACITY = 0.25;
const UPCOMING_OPACITY = 0.6;

interface NoteRollProps {
  notes: readonly PartNote[];
  parts: readonly ScorePart[];
  lengthBeats: number;
  bpm: number;
  playing: boolean;
  /** Changes on every transport start. */
  epoch: number;
  subscribeToBeats: (listener: (beat: number) => void) => () => void;
  subscribeToNotes: (listener: NoteListener) => () => void;
}

/** A linear move of the roll's position, in beats. */
interface Glide {
  from: number;
  to: number;
  startedAt: number;
  durationMs: number;
}

interface MountedBar {
  view: ViewRef;
  endBeat: number;
  isLit: boolean;
  /** What the view shows now, so a frame only touches bars that change. */
  opacity: number;
}

/** What the frame loop draws from, outside React state. */
interface Roll {
  /** The beat under the playhead. */
  position: number;
  glide: Glide | null;
  playheadX: number;
  bars: Map<string, MountedBar>;
}

function paintBar(bar: MountedBar, position: number) {
  const opacity = bar.isLit
    ? 1
    : position >= bar.endBeat
      ? PAST_OPACITY
      : UPCOMING_OPACITY;
  if (opacity !== bar.opacity) {
    bar.opacity = opacity;
    bar.view.opacity = opacity;
  }
}

/**
 * The size of the view behind `ref`. NitroUI reports no layout events, so the
 * view is measured after each commit, once the platform has laid it out.
 */
function useMeasuredSize(ref: RefObject<ViewRef | null>) {
  const [size, setSize] = useState({ width: 0, height: 0 });
  // A resize lays the view out again without a commit of its own.
  useWindowSize();

  useLayoutEffect(() => {
    const frame = requestAnimationFrame(() => {
      const { width, height } = ref.current?.getFrame() ?? size;
      if (width !== size.width || height !== size.height) {
        setSize({ width, height });
      }
    });
    return () => cancelAnimationFrame(frame);
  });

  return size;
}

const NoteRoll: FC<NoteRollProps> = ({
  notes,
  parts,
  lengthBeats,
  bpm,
  playing,
  epoch,
  subscribeToBeats,
  subscribeToNotes,
}) => {
  const rollRef = useRef<ViewRef>(null);
  const scrollerRef = useRef<ViewRef>(null);
  const size = useMeasuredSize(rollRef);
  const [beat, setBeat] = useState(0);
  const [lit, setLit] = useState<ReadonlySet<string>>(new Set());
  const roll = useRef<Roll>({
    position: 0,
    glide: null,
    playheadX: 0,
    bars: new Map(),
  });
  const msPerBeat = 60000 / bpm;

  // Every transport start begins from the top of the score.
  useEffect(() => {
    roll.current.glide = null;
    roll.current.position = 0;
    setBeat(0);
    setLit(new Set());
  }, [epoch, roll]);

  useEffect(() => {
    if (!playing) {
      roll.current.glide = null;
    }
  }, [playing, roll]);

  // Each beat glides the roll to the next one; a phone that joined late, or a
  // late timer, snaps first so the playhead never drifts off the music.
  useEffect(
    () =>
      subscribeToBeats((heardBeat) => {
        setBeat(heardBeat);
        roll.current.glide = {
          from:
            Math.abs(roll.current.position - heardBeat) > 0.5
              ? heardBeat
              : roll.current.position,
          to: heardBeat + 1,
          startedAt: performance.now(),
          durationMs: msPerBeat,
        };
      }),
    [subscribeToBeats, msPerBeat, roll]
  );

  useEffect(() => {
    const timers = new Set<ReturnType<typeof setTimeout>>();
    const unsubscribe = subscribeToNotes((cue) => {
      setLit((current) => new Set(current).add(cue.key));
      const timer = setTimeout(
        () => {
          timers.delete(timer);
          setLit((current) => {
            const next = new Set(current);
            next.delete(cue.key);
            return next;
          });
        },
        Math.max(MIN_LIT_MS, cue.durationMs)
      );
      timers.add(timer);
    });
    return () => {
      unsubscribe();
      timers.forEach((timer) => clearTimeout(timer));
    };
  }, [subscribeToNotes]);

  const rollWidth = Math.max(0, size.width - GUTTER_WIDTH);
  const playheadX = rollWidth * PLAYHEAD_AT;
  useLayoutEffect(() => {
    roll.current.playheadX = playheadX;
  }, [roll, playheadX]);

  // Moves the roll under the playhead every frame, and dims each note the
  // frame its end crosses the playhead, rather than on the next beat cue.
  useEffect(() => {
    let shownX = Number.NaN;
    let movedScroller: ViewRef | null = null;
    let frame = requestAnimationFrame(function draw() {
      frame = requestAnimationFrame(draw);

      const { glide } = roll.current;
      if (glide) {
        const progress = Math.min(
          1,
          (performance.now() - glide.startedAt) / glide.durationMs
        );
        roll.current.position = glide.from + (glide.to - glide.from) * progress;
      }
      const x = roll.current.playheadX - roll.current.position * BEAT_WIDTH;
      const scroller = scrollerRef.current;
      // The scroller is a new view whenever the grid comes back.
      if (scroller && (x !== shownX || scroller !== movedScroller)) {
        shownX = x;
        movedScroller = scroller;
        scroller.setTranslation(x, 0, 0);
      }
      roll.current.bars.forEach((bar) => paintBar(bar, roll.current.position));
    });
    return () => cancelAnimationFrame(frame);
  }, [roll]);

  const grid = useMemo(() => gridFor(notes), [notes]);
  const rowHeight = grid ? size.height / grid.rows.length : 0;
  const rowTop = (midi: number) => (grid?.rowOf.get(midi) ?? 0) * rowHeight;

  const firstBeat = Math.floor(beat - playheadX / BEAT_WIDTH) - 1;
  const lastBeat = Math.ceil(beat + (rollWidth - playheadX) / BEAT_WIDTH) + 2;
  const visible = useMemo(
    () => notesBetween(notes, lengthBeats, firstBeat, lastBeat),
    [notes, lengthBeats, firstBeat, lastBeat]
  );

  return (
    <View layout={{ flex: 1 }}>
      <View
        ref={rollRef}
        layout={{ flex: 1, overflow: 'hidden' }}
        style={{ cornerRadius: 12, background: colors.recess }}
      >
        {grid && size.height > 0 && (
          <>
            <RowGrid
              rows={grid.rows}
              rowHeight={rowHeight}
              width={size.width}
            />
            <View
              layout={{
                position: 'absolute',
                top: 0,
                right: 0,
                bottom: 0,
                left: GUTTER_WIDTH,
                overflow: 'hidden',
              }}
            >
              <View ref={scrollerRef} layout={FILL}>
                {beatLines(firstBeat, lastBeat, size.height)}
                {visible.map(({ note, key, startBeat }) => (
                  <NoteBar
                    key={key}
                    noteKey={key}
                    left={startBeat * BEAT_WIDTH}
                    width={Math.max(4, note.duration * BEAT_WIDTH - 2)}
                    top={rowTop(note.midi) + 1}
                    height={Math.max(3, rowHeight - 2)}
                    color={parts[note.partIndex]?.color ?? colors.blue}
                    endBeat={startBeat + note.duration}
                    isLit={lit.has(key)}
                    roll={roll}
                  />
                ))}
              </View>
              <View
                isUserInteractionEnabled={false}
                layout={{
                  position: 'absolute',
                  top: 0,
                  bottom: 0,
                  left: playheadX,
                  width: 2,
                }}
                style={{ background: colors.textPrimary }}
              />
            </View>
          </>
        )}
        {!grid && (
          <Text
            {...typography.hint}
            textAlign="center"
            layout={{ marginTop: 24 }}
          >
            no notes in this part
          </Text>
        )}
      </View>
    </View>
  );
};

const FILL = {
  position: 'absolute',
  top: 0,
  right: 0,
  bottom: 0,
  left: 0,
} as const;

interface NoteBarProps {
  noteKey: string;
  left: number;
  width: number;
  top: number;
  height: number;
  color: string;
  endBeat: number;
  isLit: boolean;
  roll: RefObject<Roll>;
}

// Its opacity belongs to the frame loop, which finds the bar through
// `roll.current.bars`; React only places and colours it.
const NoteBar = memo<NoteBarProps>(function NoteBar({
  noteKey,
  left,
  width,
  top,
  height,
  color,
  endBeat,
  isLit,
  roll,
}) {
  const ref = useRef<ViewRef>(null);

  useLayoutEffect(() => {
    const view = ref.current;
    if (!view) {
      return;
    }
    const { bars, position } = roll.current;
    const bar: MountedBar = { view, endBeat, isLit, opacity: Number.NaN };
    bars.set(noteKey, bar);
    paintBar(bar, position);
    return () => {
      bars.delete(noteKey);
    };
  }, [roll, noteKey, endBeat, isLit]);

  return (
    <View
      ref={ref}
      layout={{
        position: 'absolute',
        left,
        width,
        top,
        height,
        borderWidth: isLit ? 1 : 0,
      }}
      style={{
        cornerRadius: 3,
        background: color,
        borderColor: colors.textPrimary,
      }}
    />
  );
});

// Faint rows, labelled on the left: semitones (stronger on every C, black
// keys shaded) so intervals can be read off the grid, or one row per drum.
const RowGrid = memo<{
  rows: readonly GridRow[];
  rowHeight: number;
  width: number;
}>(function RowGrid({ rows, rowHeight, width }) {
  // Every label fits once rows are as tall as the text; thinner rows label
  // only their octaves (Cs), which sit twelve rows apart, centred on the row
  // and spilling over its neighbours.
  const labelEveryRow = rowHeight >= LABEL_HEIGHT;
  const height = rows.length * rowHeight;
  return (
    <View layout={FILL}>
      {rows.map((row, index) => (
        <View
          key={row.id}
          layout={{
            position: 'absolute',
            left: 0,
            top: index * rowHeight,
            height: rowHeight,
            width,
            justifyContent: 'flex-end',
          }}
          style={{
            background:
              row.shade === 'blackKey' ? colors.background : undefined,
          }}
        >
          {/* A view has one border width for all sides: the row's bottom
              edge is a line of its own. */}
          <View
            layout={{ height: HAIRLINE_WIDTH }}
            style={{
              background:
                row.shade === 'octave' ? colors.textMuted : colors.track,
            }}
          />
        </View>
      ))}
      {rows.map((row, index) =>
        row.label !== null && (labelEveryRow || row.shade === 'octave') ? (
          <Text
            key={`label-${row.id}`}
            fontSize={10}
            lineHeight={LABEL_HEIGHT}
            color={colors.textMuted}
            textAlign="end"
            numberOfLines={1}
            layout={{
              position: 'absolute',
              left: 0,
              width: GUTTER_WIDTH - 4,
              height: LABEL_HEIGHT,
              top: Math.min(
                height - LABEL_HEIGHT,
                Math.max(0, (index + 0.5) * rowHeight - LABEL_HEIGHT / 2)
              ),
            }}
          >
            {row.label}
          </Text>
        ) : null
      )}
    </View>
  );
});

function beatLines(firstBeat: number, lastBeat: number, height: number) {
  const lines = [];
  for (let beat = Math.max(0, firstBeat); beat <= lastBeat; beat += 1) {
    const isBar = beat % BEATS_PER_BAR === 0;
    lines.push(
      <View
        key={`beat-${beat}`}
        layout={{
          position: 'absolute',
          top: 0,
          left: beat * BEAT_WIDTH,
          height,
          width: isBar ? 1 : HAIRLINE_WIDTH,
        }}
        style={{ background: isBar ? colors.textMuted : colors.track }}
      />
    );
    if (isBar) {
      lines.push(
        <Text
          key={`bar-${beat}`}
          fontSize={10}
          color={colors.textMuted}
          layout={{
            position: 'absolute',
            top: 2,
            left: beat * BEAT_WIDTH + 4,
            width: 30,
          }}
        >
          {String(beat / BEATS_PER_BAR + 1)}
        </Text>
      );
    }
  }
  return lines;
}

interface GridRow {
  id: string;
  label: string | null;
  shade?: 'blackKey' | 'octave';
}

interface Grid {
  /** Top to bottom. */
  rows: GridRow[];
  /** Row index of each midi value (a drum piece's keys share one row). */
  rowOf: Map<number, number>;
}

// Cymbals on top, kick at the bottom, like a drum chart.
export const DRUM_ROW_ORDER: readonly DrumPiece[] = [
  'crash',
  'ride',
  'openHat',
  'closedHat',
  'highTom',
  'lowTom',
  'clap',
  'snare',
  'kick',
];

function gridFor(notes: readonly PartNote[]): Grid | null {
  if (notes.length === 0) {
    return null;
  }
  return notes.every((note) => note.timbre === 'kit')
    ? drumGrid(notes)
    : pitchGrid(notes);
}

function pitchGrid(notes: readonly PartNote[]): Grid {
  let low = Number.POSITIVE_INFINITY;
  let high = Number.NEGATIVE_INFINITY;
  for (const note of notes) {
    low = Math.min(low, note.midi - 1);
    high = Math.max(high, note.midi + 1);
  }
  const labelOctavesOnly = high - low > 24;
  const rows: GridRow[] = [];
  const rowOf = new Map<number, number>();
  for (let midi = high; midi >= low; midi -= 1) {
    const isC = midi % 12 === 0;
    rowOf.set(midi, rows.length);
    rows.push({
      id: `pitch-${midi}`,
      label: !labelOctavesOnly || isC ? noteName(midi) : null,
      shade: isC
        ? 'octave'
        : [1, 3, 6, 8, 10].includes(midi % 12)
          ? 'blackKey'
          : undefined,
    });
  }
  return { rows, rowOf };
}

function drumGrid(notes: readonly PartNote[]): Grid {
  const used = new Set(
    notes.map((note) => drumPieceFor(note.midi)).filter((piece) => piece)
  );
  const pieces = DRUM_ROW_ORDER.filter((piece) => used.has(piece));
  const rowOf = new Map<number, number>();
  pieces.forEach((piece, index) => {
    for (const key of DRUM_PIECES[piece].keys) {
      rowOf.set(key, index);
    }
  });
  return {
    rows: pieces.map((piece) => ({
      id: `drum-${piece}`,
      label: DRUM_PIECES[piece].label,
    })),
    rowOf,
  };
}

// The notes that overlap [firstBeat, lastBeat] on the transport's beat line,
// across as many loops of the score as the window spans.
function notesBetween(
  notes: readonly PartNote[],
  lengthBeats: number,
  firstBeat: number,
  lastBeat: number
) {
  const visible: { note: PartNote; key: string; startBeat: number }[] = [];
  if (lengthBeats <= 0) {
    return visible;
  }
  const firstCycle = Math.max(0, Math.floor(firstBeat / lengthBeats) - 1);
  const lastCycle = Math.floor(lastBeat / lengthBeats);
  for (let cycle = firstCycle; cycle <= lastCycle; cycle += 1) {
    notes.forEach((note, index) => {
      const startBeat = cycle * lengthBeats + note.beat;
      if (startBeat <= lastBeat && startBeat + note.duration >= firstBeat) {
        visible.push({ note, key: `${cycle}:${index}`, startBeat });
      }
    });
  }
  return visible;
}

export default NoteRoll;
