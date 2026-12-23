/**
 * A melody note the player taps. Times are in steps (eighth notes) from the
 * first bar.
 */
export interface Note {
  step: number;
  midi: number;
  lane: number;
}

export type Chord = keyof typeof chords;

/** Drum and bass steps of one bar: `x` plays, anything else rests. */
export interface Groove {
  kick: string;
  clap: string;
  hat: string;
  bass: string;
}

export interface Song {
  id: string;
  title: string;
  remix: string;
  bpm: number;
  /** Palette rotation of the backdrop, 0–1. */
  hue: number;
  /** Lane colours, left to right. */
  colors: readonly [string, string, string, string];
  groove: Groove;
  notes: readonly Note[];
  /** One chord per bar. */
  harmony: readonly Chord[];
}

export const laneCount = 4;
export const stepsPerBar = 8;

/** MIDI notes, root first. */
export const chords = {
  Am: [45, 57, 60, 64],
  E: [40, 56, 59, 64],
  C: [48, 60, 64, 67],
  G: [43, 59, 62, 67],
} as const;

const pitchClasses = [
  'C',
  'C#',
  'D',
  'D#',
  'E',
  'F',
  'F#',
  'G',
  'G#',
  'A',
  'A#',
  'B',
];

function toMidi(name: string) {
  return (
    (Number(name.slice(-1)) + 1) * 12 + pitchClasses.indexOf(name.slice(0, -1))
  );
}

type Bar = readonly [melody: string, chord: Chord];

/**
 * Lanes follow the melody: within a bar, higher notes sit further right. A note
 * right after another one never shares its lane, where the two tiles would
 * overlap.
 */
export function toNotes(bars: readonly Bar[]): Note[] {
  const notes: Note[] = [];
  bars.forEach(([melody], bar) => {
    const steps = melody.split(' ');
    const pitches = [
      ...new Set(steps.filter((name) => name !== '.').map(toMidi)),
    ];
    pitches.sort((a, b) => a - b);
    steps.forEach((name, position) => {
      if (name === '.') return;
      const midi = toMidi(name);
      const step = bar * stepsPerBar + position;
      let lane =
        pitches.length === 1
          ? bar % laneCount
          : Math.round(
              (pitches.indexOf(midi) / (pitches.length - 1)) * (laneCount - 1)
            );
      const previous = notes.at(-1);
      if (previous && previous.lane === lane && previous.step === step - 1) {
        lane +=
          lane === 0 || (midi > previous.midi && lane < laneCount - 1) ? 1 : -1;
      }
      notes.push({ step, midi, lane });
    });
  });
  return notes;
}

// Beethoven, Bagatelle No. 25 (1810). Each 3/8 bar of the original fills one 4/4 bar here.
const theme: Bar[] = [
  ['E5 D#5 E5 D#5 E5 B4 D5 C5', 'Am'],
  ['A4 . . . . C4 E4 A4', 'Am'],
  ['B4 . . . . E4 G#4 B4', 'E'],
  ['C5 . . . . . . E4', 'Am'],
  ['E5 D#5 E5 D#5 E5 B4 D5 C5', 'Am'],
  ['A4 . . . . C4 E4 A4', 'Am'],
  ['B4 . . . . E4 C5 B4', 'E'],
];

const bridge: Bar[] = [
  ['A4 . . . . B4 C5 D5', 'Am'],
  ['E5 . . . . G4 F5 E5', 'C'],
  ['D5 . . . . F4 E5 D5', 'G'],
  ['C5 . . . . E4 D5 C5', 'Am'],
  ['B4 . . . E4 . E5 .', 'E'],
  ['E5 . D#5 . E5 . D#5 .', 'E'],
  ['E5 D#5 E5 D#5 E5 D#5 E5 D#5', 'E'],
];

/** The theme again with the left hand's arpeggios filling the gaps. */
const drop: Bar[] = [
  ['E5 D#5 E5 D#5 E5 B4 D5 C5', 'Am'],
  ['A4 . E4 A4 . C4 E4 A4', 'Am'],
  ['B4 . E4 B4 . E4 G#4 B4', 'E'],
  ['C5 . E4 A4 C5 . . E4', 'Am'],
  ['E5 D#5 E5 D#5 E5 B4 D5 C5', 'Am'],
  ['A4 . E4 A4 . C4 E4 A4', 'Am'],
  ['B4 . E4 B4 . E4 C5 B4', 'E'],
  ['A4 . . . . . . .', 'Am'],
];

const furEliseBars = [...theme, ...bridge, ...drop];
const furElise = {
  title: 'Für Elise',
  notes: toNotes(furEliseBars),
  harmony: furEliseBars.map(([, chord]) => chord),
};

export const songs: readonly Song[] = [
  {
    ...furElise,
    id: 'midnight-house',
    remix: 'Midnight House',
    bpm: 122,
    hue: 0.62,
    colors: ['#ff4fd8', '#b15cff', '#5c8bff', '#39e6ff'],
    groove: {
      kick: 'x.x.x.x.',
      clap: '..x...x.',
      hat: '.x.x.x.x',
      bass: '.x.x.x.x',
    },
  },
  {
    ...furElise,
    id: 'slow-burn',
    remix: 'Slow Burn',
    bpm: 94,
    hue: 0.02,
    colors: ['#ffd34f', '#ff9a4f', '#ff5f6d', '#ff4fa3'],
    groove: {
      kick: 'x..x....',
      clap: '....x...',
      hat: 'xxxxxxxx',
      bass: 'x..x..x.',
    },
  },
  {
    ...furElise,
    id: 'hyperdrive',
    remix: 'Hyperdrive',
    bpm: 156,
    hue: 0.36,
    colors: ['#c6ff4f', '#4fffa0', '#4fffe9', '#4fb4ff'],
    groove: {
      kick: 'x....x..',
      clap: '..x...x.',
      hat: 'xxxxxxxx',
      bass: 'x.xx.xx.',
    },
  },
];
