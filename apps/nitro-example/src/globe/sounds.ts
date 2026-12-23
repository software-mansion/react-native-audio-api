// Like the game's instruments, each sound is computed once and played from a buffer.

function render(
  sampleRate: number,
  seconds: number,
  sampleAt: (time: number) => number
) {
  const samples = new Float32Array(Math.floor(sampleRate * seconds));
  for (let index = 0; index < samples.length; index++) {
    samples[index] = sampleAt(index / sampleRate);
  }
  // A cut-off tail clicks.
  const fade = Math.floor(sampleRate * 0.01);
  for (let index = 0; index < fade; index++) {
    samples[samples.length - 1 - index] *= index / fade;
  }
  return samples;
}

const noise = () => Math.random() * 2 - 1;

/** A partial that fades at its own rate. */
const partial = (time: number, frequency: number, decay: number) =>
  Math.sin(2 * Math.PI * frequency * time) * Math.exp(-time * decay);

/**
 * A plucked steel tine. 6.27 is the second mode of a bar clamped at one end;
 * the third would alias when the highest notes speed the buffer up.
 */
export function renderTine(sampleRate: number, frequency: number) {
  return render(sampleRate, 2.4, (time) => {
    const ring =
      partial(time, frequency, 2.2) +
      partial(time, frequency * 1.003, 2.6) * 0.5 +
      partial(time, frequency * 2.01, 5) * 0.22 +
      partial(time, frequency * 6.27, 16) * 0.3;
    const tick = noise() * Math.exp(-time * 420) * 0.12;
    return (ring * Math.min(1, time * 1500) + tick) * 0.5;
  });
}

/** A snowflake touching the glass. */
export function renderGlass(sampleRate: number, frequency: number) {
  return render(
    sampleRate,
    0.5,
    (time) =>
      (partial(time, frequency, 11) +
        partial(time, frequency * 2.76, 26) * 0.4) *
      Math.min(1, time * 2500) *
      0.6
  );
}

/** An impulse response: a smooth, dark hall. Each call is a different channel. */
export function renderHall(sampleRate: number) {
  let smoothed = 0;
  return render(sampleRate, 2.4, (time) => {
    const damping = 0.25 + 0.6 * Math.exp(-time * 3);
    smoothed += (noise() - smoothed) * damping;
    return smoothed * Math.exp(-time * 2.6) * Math.min(1, time * 120);
  });
}
