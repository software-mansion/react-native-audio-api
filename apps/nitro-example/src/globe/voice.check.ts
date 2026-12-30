// Checks how a sung note is tuned: `bun src/globe/voice.check.ts`. Silent when all is well.
import { tuneVoice } from './voice';

function check(isTrue: boolean, what: string) {
  if (!isTrue) throw new Error(what);
}

const rate = 48_000;

/** A wobbling voice with harmonics, between two silences. */
function sung(frequency: number, seconds: number, wobble = 0.03) {
  let turns = 0;
  return Float32Array.from({ length: rate * (seconds + 0.6) }, (_, index) => {
    const time = index / rate - 0.3;
    const hiss = (Math.random() - 0.5) * 0.004;
    if (time < 0 || time > seconds) return hiss;
    const drift = 1 + wobble * Math.sin(2 * Math.PI * 1.3 * time);
    turns += (frequency * drift) / rate;
    return [1, 0.8, 0.9, 0.4, 0.3].reduce(
      (sum, level, k) =>
        sum + level * 0.08 * Math.sin(2 * Math.PI * turns * (k + 1)),
      hiss
    );
  });
}

for (const frequency of [98, 147, 220, 330, 523, 698]) {
  const voice = tuneVoice(sung(frequency, 1.4), rate);
  const midi = 69 + 12 * Math.log2(frequency / 440);
  check(voice !== null, `${frequency} Hz is heard`);
  check(
    Math.abs(voice!.midi - midi) < 0.6,
    `${frequency} Hz is found: ${voice!.midi} for ${midi}`
  );
  // Tuned again, the note no longer wobbles: every part of it has the same pitch.
  const pitches = [0.05, 0.4, 0.75].map(
    (from) =>
      tuneVoice(voice!.samples.slice(from * rate, (from + 0.45) * rate), rate)
        ?.midi ?? 0
  );
  check(
    pitches.every((pitch) => Math.abs(pitch - voice!.midi) < 0.12),
    `${frequency} Hz is held in tune: ${pitches.join()} for ${voice!.midi}`
  );
}
check(tuneVoice(sung(220, 0.45), rate) !== null, 'a short note is enough');
check(
  tuneVoice(new Float32Array(rate), rate) === null,
  'silence is not a voice'
);
check(
  tuneVoice(
    Float32Array.from({ length: rate }, () => Math.random() - 0.5),
    rate
  ) === null,
  'noise is not a voice'
);
