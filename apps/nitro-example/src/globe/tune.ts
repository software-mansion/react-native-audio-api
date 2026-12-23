/** MIDI notes: the melody's octave, then the chords below it. */
const melodyPitches: Record<string, number> = {
  C: 84,
  D: 86,
  E: 88,
  F: 89,
  G: 91,
};
const chords = {
  C: [60, 64, 67],
  D: [62, 66, 69],
  F: [65, 69, 72],
  G: [67, 71, 74],
} as const;

const stepsPerBar = 8;
/** An eighth note at 176 BPM. */
export const stepSeconds = 30 / 176;

/** Which note of the bar's chord plays on each step. */
const accompaniment = '0...1.2.';
/** Fills the bars where the melody holds one note. */
const heldAccompaniment = '0.1.2.1.';

type Bar = readonly [melody: string, chord: keyof typeof chords];

// James Lord Pierpont, "Jingle Bells" (1857): the chorus.
const opening: Bar[] = [
  ['E.E.E...', 'C'],
  ['E.E.E...', 'C'],
  ['E.G.C..D', 'C'],
  ['E.......', 'C'],
  ['F.F.F..F', 'F'],
  ['F.E.E.EE', 'C'],
];
const bars: Bar[] = [
  ...opening,
  ['E.D.D.E.', 'D'],
  ['D...G...', 'G'],
  ...opening,
  ['G.G.F.D.', 'G'],
  ['C.......', 'C'],
];

export interface TuneNote {
  midi: number;
  isMelody: boolean;
}

/** The notes that start on each step of the loop. */
const steps: TuneNote[][] = bars.flatMap(([melody, chord]) => {
  const isHeld = melody.replaceAll('.', '').length === 1;
  const backing = isHeld ? heldAccompaniment : accompaniment;
  return Array.from({ length: stepsPerBar }, (_, position) => {
    const notes: TuneNote[] = [];
    const letter = melody[position];
    const degree = backing[position];
    if (letter !== '.') {
      notes.push({ midi: melodyPitches[letter], isMelody: true });
    }
    if (degree !== '.') {
      notes.push({ midi: chords[chord][Number(degree)], isMelody: false });
    }
    return notes;
  });
});

export const notesAt = (step: number) => steps[step % steps.length];

export const chordAt = (step: number) =>
  chords[bars[Math.floor(step / stepsPerBar) % bars.length][1]];

const pitches = steps.flat().map(({ midi }) => midi);
export const lowestMidi = Math.min(...pitches);
export const highestMidi = Math.max(...pitches);
