/** A sung note, made ready to be played at any pitch. */
export interface Voice {
  samples: Float32Array<ArrayBuffer>;
  /** The note it was sung at, as a MIDI number with a fraction. */
  midi: number;
}

/** Enough to find a pitch in, at a fraction of the work. */
const analysisRate = 12_000;
const frameSeconds = 0.02;
const windowSeconds = 0.025;
const pitchRange = { lowest: 75, highest: 900 };
/** The most of a note that is used: more would only take longer. */
const longestNote = 1.6;
const shortestNote = 0.25;
/** A bigger step than this, in semitones per frame, is another note. */
const biggestSlide = 1.5;
const noteSeconds = 1.5;
const seamSeconds = 0.04;
/** As loud as the carollers' own voices. */
const loudness = 0.16;

const semitones = (ratio: number) => 12 * Math.log2(ratio);

/** The pitch around a sample, in Hz, or 0 where nobody sings. */
function pitchAt(samples: Float32Array, from: number, rate: number) {
  const size = Math.floor(windowSeconds * rate);
  const shortest = Math.floor(rate / pitchRange.highest);
  const longest = Math.ceil(rate / pitchRange.lowest);
  if (from + size + longest + 1 >= samples.length) return 0;
  const match = (lag: number) => {
    let [product, here, there] = [0, 1e-9, 1e-9];
    for (let index = from; index < from + size; index++) {
      const a = samples[index];
      const b = samples[index + lag];
      product += a * b;
      here += a * a;
      there += b * b;
    }
    return product / Math.sqrt(here * there);
  };
  const matches = new Float32Array(longest + 2);
  let best = 0;
  for (let lag = shortest - 1; lag <= longest + 1; lag++) {
    matches[lag] = match(lag);
    if (lag >= shortest) best = Math.max(best, matches[lag]);
  }
  if (best < 0.7) return 0;
  // Two periods match as well as one: the first good match is the pitch.
  for (let lag = shortest; lag <= longest; lag++) {
    const [before, here, after] = matches.subarray(lag - 1, lag + 2);
    if (here < best * 0.92 || here < before || here < after) continue;
    const bend = before - 2 * here + after;
    return rate / (lag + (bend < 0 ? (0.5 * (before - after)) / bend : 0));
  }
  return 0;
}

/** The longest stretch of one held note: its first frame and its pitches. */
function longestRun(pitches: readonly number[]) {
  let best = { from: 0, pitches: [] as number[] };
  let from = 0;
  for (let index = 1; index <= pitches.length; index++) {
    const isHeld =
      index < pitches.length &&
      pitches[index] > 0 &&
      pitches[index - 1] > 0 &&
      Math.abs(semitones(pitches[index] / pitches[index - 1])) < biggestSlide;
    if (isHeld) continue;
    if (pitches[from] > 0 && index - from > best.pitches.length) {
      best = { from, pitches: pitches.slice(from, index) };
    }
    from = index;
  }
  return best;
}

/**
 * Finds the note in a recording and holds it perfectly in tune, for as long as
 * a caroller needs it. Null when nobody sang.
 */
export function tuneVoice(recording: Float32Array, rate: number): Voice | null {
  const factor = Math.max(1, Math.floor(rate / analysisRate));
  const small = Float32Array.from(
    { length: Math.floor(recording.length / factor) },
    (_, index) => {
      let sum = 0;
      for (let k = 0; k < factor; k++) sum += recording[index * factor + k];
      return sum / factor;
    }
  );
  const smallRate = rate / factor;
  const frame = Math.floor(frameSeconds * smallRate);
  const levels = Array.from(
    { length: Math.floor(small.length / frame) },
    (_, index) =>
      small
        .subarray(index * frame, (index + 1) * frame)
        .reduce((sum, sample) => sum + sample * sample, 0) / frame
  );
  const loudest = Math.max(0, ...levels);
  if (loudest < 1e-6) return null;
  const run = longestRun(
    levels.map((level, index) =>
      level > loudest * 0.03 ? pitchAt(small, index * frame, smallRate) : 0
    )
  );
  // The way into a note slides, so it is left out when there is enough.
  const skipped = run.pitches.length * frameSeconds > 0.6 ? 6 : 0;
  const pitches = run.pitches.slice(
    skipped,
    skipped + Math.floor(longestNote / frameSeconds)
  );
  if (pitches.length * frameSeconds < shortestNote) return null;
  const pitch = [...pitches].sort((a, b) => a - b)[pitches.length >> 1];

  // Reading faster where the voice was flat and slower where it was sharp evens out the pitch.
  const start = (run.from + skipped) * frame * factor;
  const steady: number[] = [];
  for (let at = 0; at < pitches.length - 1;) {
    const index = Math.floor(at);
    const way = at - index;
    const here = pitches[index] * (1 - way) + pitches[index + 1] * way;
    const position = start + at * frame * factor;
    const whole = Math.floor(position);
    const between = position - whole;
    steady.push(
      recording[whole] * (1 - between) + recording[whole + 1] * between
    );
    at += pitch / here / (frame * factor);
  }

  // A short note repeats, by whole periods so that the seams line up.
  const seam = Math.floor(seamSeconds * rate);
  const period = rate / pitch;
  const turns = Math.floor((steady.length - seam - 1) / period);
  const loop = Math.round(turns * period);
  const held = Float32Array.from(
    { length: Math.floor(noteSeconds * rate) },
    (_, index) => {
      const at = index % loop;
      if (index < loop || at >= seam) return steady[at];
      const way = at / seam;
      return steady[at] * way + steady[loop + at] * (1 - way);
    }
  );
  const level = Math.sqrt(
    held.reduce((sum, sample) => sum + sample * sample, 0) / held.length
  );
  const samples = held.map((sample, index) => {
    const time = index / rate;
    const envelope =
      Math.min(1, time * 25) *
      Math.exp(-time * 1.7) *
      Math.min(1, (noteSeconds - time) * 20);
    return Math.tanh((sample / level) * loudness * 2) * envelope;
  });
  return { samples, midi: 69 + semitones(pitch / 440) };
}
