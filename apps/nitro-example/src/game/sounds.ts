// The band's instruments, computed once as short buffers. A buffer source per hit is far cheaper
// than live oscillators and filters, which keeps fast passages free of dropouts.

function render(
  sampleRate: number,
  seconds: number,
  sampleAt: (time: number, index: number) => number
) {
  const samples = new Float32Array(Math.floor(sampleRate * seconds));
  for (let index = 0; index < samples.length; index++) {
    samples[index] = sampleAt(index / sampleRate, index);
  }
  // A cut-off tail clicks.
  const fade = Math.floor(sampleRate * 0.01);
  for (let index = 0; index < fade; index++) {
    samples[samples.length - 1 - index] *= index / fade;
  }
  return samples;
}

const noise = () => Math.random() * 2 - 1;

/** White noise with its low end removed. */
function brightNoise() {
  let previous = 0;
  return () => {
    const current = noise();
    const bright = current - previous;
    previous = current;
    return bright * 0.5;
  };
}

export function renderKick(sampleRate: number) {
  let phase = 0;
  return render(sampleRate, 0.36, (time) => {
    phase += (2 * Math.PI * (46 + 190 * Math.exp(-time * 34))) / sampleRate;
    const click = noise() * Math.exp(-time * 500) * 0.35;
    return Math.tanh((Math.sin(phase) * 1.9 + click) * Math.exp(-time * 7));
  });
}

export function renderClap(sampleRate: number) {
  return render(sampleRate, 0.28, (time) => {
    const bursts = [0, 0.011, 0.023].reduce(
      (sum, start) =>
        sum + (time >= start ? Math.exp(-(time - start) * 160) : 0),
      0
    );
    return noise() * (bursts * 0.7 + Math.exp(-time * 17) * 0.7);
  });
}

export function renderHat(sampleRate: number) {
  const hiss = brightNoise();
  return render(
    sampleRate,
    0.09,
    (time) => hiss() * Math.exp(-time * 62) * 1.4
  );
}

/**
 * Harmonics that fade faster the higher they are: a filter sweep without a
 * filter.
 */
function harmonics(
  time: number,
  frequency: number,
  count: number,
  decay: number
) {
  let sum = 0;
  for (let harmonic = 1; harmonic <= count; harmonic++) {
    sum +=
      (Math.sin(2 * Math.PI * frequency * harmonic * time) / harmonic) *
      Math.exp(-time * decay * harmonic);
  }
  return sum;
}

export function renderBass(sampleRate: number, frequency: number) {
  return render(
    sampleRate,
    0.34,
    (time) =>
      Math.tanh(
        harmonics(time, frequency, 12, 2.6) * Math.min(1, time * 400) * 1.3
      ) * 0.62
  );
}

/** Three slightly detuned strings, for width. */
export function renderPluck(sampleRate: number, frequency: number) {
  return render(sampleRate, 1.1, (time) => {
    const strings = [0.9965, 1, 1.0041].reduce(
      (sum, detune) => sum + harmonics(time, frequency * detune, 9, 1.7),
      0
    );
    return strings * Math.min(1, time * 700) * Math.exp(-time * 1.6) * 0.24;
  });
}

/** An impulse response: a diffuse tail behind two early echoes. */
export function renderRoom(sampleRate: number) {
  return render(sampleRate, 1.5, (time) => {
    const echo = [0.19, 0.37].some((at) => Math.abs(time - at) < 0.002)
      ? 1.5
      : 0;
    return noise() * (Math.exp(-time * 4.2) * 0.5 + echo);
  });
}
