import type { Note } from './songs';

export type Grade = 'perfect' | 'great' | 'good';

export interface TimedNote extends Note {
  id: number;
  /** Seconds from the first bar. */
  time: number;
}

export interface Hit {
  note: TimedNote;
  grade: Grade;
}

/** How far from a note's time a tap still counts, in seconds. */
const windows: readonly (readonly [Grade, number])[] = [
  ['perfect', 0.065],
  ['great', 0.115],
  ['good', 0.18],
];
const widestWindow = 0.18;
const points: Record<Grade, number> = { perfect: 100, great: 70, good: 40 };
const combosPerMultiplier = 10;
const highestMultiplier = 4;

/** One play-through: which notes are still open, and the score so far. */
export class Match {
  score = 0;
  combo = 0;
  longestCombo = 0;
  misses = 0;
  readonly hits: Record<Grade, number> = { perfect: 0, great: 0, good: 0 };

  private readonly open: TimedNote[];

  constructor(readonly notes: readonly TimedNote[]) {
    this.open = [...notes];
  }

  get multiplier() {
    return Math.min(
      highestMultiplier,
      1 + Math.floor(this.combo / combosPerMultiplier)
    );
  }

  /** Share of the points a flawless run would score without multipliers, 0–1. */
  get accuracy() {
    const earned = windows.reduce(
      (sum, [grade]) => sum + this.hits[grade] * points[grade],
      0
    );
    return this.notes.length === 0
      ? 0
      : earned / (this.notes.length * points.perfect);
  }

  /** Taps a lane. Null when no note is close enough, which costs nothing. */
  tap(lane: number, time: number): Hit | null {
    const index = this.open.findIndex(
      (note) => note.lane === lane && Math.abs(note.time - time) <= widestWindow
    );
    const note = this.open[index];
    if (!note) return null;

    const offset = Math.abs(note.time - time);
    const grade = windows.find(([, limit]) => offset <= limit)?.[0] ?? 'good';
    this.open.splice(index, 1);
    this.hits[grade] += 1;
    this.combo += 1;
    this.longestCombo = Math.max(this.longestCombo, this.combo);
    this.score += points[grade] * this.multiplier;
    return { note, grade };
  }

  /** Notes whose window has passed; each one breaks the combo. */
  expire(time: number): TimedNote[] {
    const missed: TimedNote[] = [];
    while (this.open[0] && this.open[0].time + widestWindow < time) {
      missed.push(this.open.shift()!);
    }
    if (missed.length > 0) {
      this.misses += missed.length;
      this.combo = 0;
    }
    return missed;
  }

  /** Notes due by now, for the autoplayer. */
  due(time: number): readonly TimedNote[] {
    return this.open.filter((note) => note.time <= time);
  }
}
