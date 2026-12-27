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

/**
 * A church bell: the hum, the strike note and the minor third that makes it a
 * bell.
 */
export function renderBell(sampleRate: number, frequency: number) {
  return render(sampleRate, 4, (time) => {
    const ring =
      partial(time, frequency * 0.5, 0.7) * 0.6 +
      partial(time, frequency, 1.1) +
      partial(time, frequency * 1.19, 1.5) * 0.6 +
      partial(time, frequency * 1.5, 2) * 0.35 +
      partial(time, frequency * 2.01, 2.4) * 0.6 +
      partial(time, frequency * 2.74, 4) * 0.3 +
      partial(time, frequency * 4.1, 8) * 0.25;
    return ring * Math.min(1, time * 900) * 0.3;
  });
}

/** The peaks of an open "ah": centre, width and level. */
const formants = [
  [730, 130, 1],
  [1150, 160, 0.55],
  [2700, 260, 0.2],
] as const;

/**
 * One singer's "ah". The phase of the vibrato makes each singer a different
 * one.
 */
export function renderVoice(
  sampleRate: number,
  frequency: number,
  phase: number
) {
  const harmonics = Array.from({ length: 12 }, (_, index) => {
    const pitch = frequency * (index + 1);
    const level = formants.reduce(
      (sum, [centre, width, peak]) =>
        sum + peak / (1 + ((pitch - centre) / width) ** 2),
      0.04
    );
    return level / Math.sqrt(index + 1);
  });
  return render(sampleRate, 1.2, (time) => {
    const vibrato =
      0.004 *
      Math.min(1, time * 3) *
      Math.sin(2 * Math.PI * 5.4 * time + phase);
    const turns = 2 * Math.PI * frequency * time + (vibrato * frequency) / 5.4;
    const sum = harmonics.reduce(
      (total, level, index) => total + level * Math.sin(turns * (index + 1)),
      0
    );
    const envelope = Math.min(1, time * 14) * Math.exp(-time * 2.4);
    return sum * envelope * 0.3;
  });
}

/** A gust of wind that comes and goes, so that it loops without a seam. */
export function renderWind(sampleRate: number, seconds: number) {
  let smoothed = 0;
  return render(sampleRate, seconds, (time) => {
    const swell = 0.5 - 0.5 * Math.cos((2 * Math.PI * time) / seconds);
    smoothed += (noise() - smoothed) * (0.02 + 0.05 * swell);
    return smoothed * swell;
  });
}

/** The air rushing past on the way through the glass, loudest halfway. */
export function renderRush(sampleRate: number, seconds: number) {
  let smoothed = 0;
  return render(sampleRate, seconds, (time) => {
    const near = Math.exp(-(((time / seconds - 0.5) * 6) ** 2));
    smoothed += (noise() - smoothed) * (0.03 + 0.35 * near);
    return smoothed * near;
  });
}

/** A one-pole low-pass filter's step towards its input, for a cutoff frequency. */
const follow = (frequency: number, sampleRate: number) =>
  1 - Math.exp((-2 * Math.PI * frequency) / sampleRate);

interface Burst {
  /** Seconds. */
  time: number;
  /**
   * The middle of its band of noise, and how wide the band is in octaves,
   * about.
   */
  frequency: number;
  width: number;
  seconds: number;
  level: number;
  /** -1 to 1. */
  pan: number;
}

/** Adds a burst of noise that has no pitch of its own. */
function addBurst(
  [left, right]: Float32Array[],
  sampleRate: number,
  { time, frequency, width, seconds, level, pan }: Burst
) {
  // A band-pass filter (the Audio EQ Cookbook's, 0 dB at its peak).
  const turn = (2 * Math.PI * frequency) / sampleRate;
  const alpha = (Math.sin(turn) * width) / 2;
  const scale = 1 / (1 + alpha);
  const toLeft = level * Math.sqrt((1 - pan) / 2);
  const toRight = level * Math.sqrt((1 + pan) / 2);
  const start = Math.floor(time * sampleRate);
  const length = Math.floor(seconds * sampleRate);
  let [in1, in2, out1, out2] = [0, 0, 0, 0];
  for (let index = 0; index < length; index++) {
    const input = noise() * (1 - index / length) ** 3;
    const output =
      scale *
      (alpha * (input - in2) + 2 * Math.cos(turn) * out1 - (1 - alpha) * out2);
    [in2, in1, out2, out1] = [in1, input, out1, output];
    const at = (start + index) % left.length;
    left[at] += output * toLeft;
    right[at] += output * toRight;
  }
}

/** The flames: air moving, low and soft, fluttering a little. */
function renderFlames(sampleRate: number, length: number) {
  const overlap = Math.floor(sampleRate / 2);
  const steps = {
    high: follow(380, sampleRate),
    low: follow(75, sampleRate),
    flutter: follow(5, sampleRate),
  };
  let [soft, softer, floor, flutter] = [0, 0, 0, 0];
  const bed = Float32Array.from({ length: length + overlap }, () => {
    const input = noise();
    soft += (input - soft) * steps.high;
    softer += (soft - softer) * steps.high;
    floor += (softer - floor) * steps.low;
    // Slow noise is weak: this brings it to about -0.4 to 0.4.
    flutter += (input - flutter) * steps.flutter;
    return (softer - floor) * Math.max(0.3, 1 + flutter * 14);
  });
  // Cross-faded into its own beginning, so that it loops without a seam.
  for (let index = 0; index < overlap; index++) {
    const way = index / overlap;
    bed[index] =
      bed[index] * Math.sqrt(way) + bed[length + index] * Math.sqrt(1 - way);
  }
  return bed.slice(0, length);
}

/**
 * A wood fire, in stereo: soft flames, a crackle of many tiny bursts, and
 * sometimes a log that snaps and trails off in splinters. All of it is noise,
 * because anything with a pitch sounds like drops of water. The bursts run over
 * the end, so that it loops.
 */
export function renderFire(sampleRate: number, seconds: number) {
  const length = Math.floor(sampleRate * seconds);
  const channels = [0, 1].map(() =>
    renderFlames(sampleRate, length).map((sample) => sample * 0.42)
  );
  const wait = (perSecond: number) => -Math.log(1 - Math.random()) / perSecond;

  // Most crackles are hardly there. Small ones are short and bright, and the
  // few big ones are longer and duller.
  const crackle = (time: number, size: number, pan: number) =>
    addBurst(channels, sampleRate, {
      time,
      frequency: 3600 * 2 ** (1.1 * (Math.random() - 0.5) - 1.6 * size),
      width: 1.1 + 0.8 * Math.random(),
      seconds: 0.003 + 0.012 * Math.random() + 0.018 * size,
      level: 0.05 + 1.15 * size,
      pan,
    });
  const anywhere = () => 1.3 * (Math.random() - 0.5);

  for (let time = wait(9); time < seconds; time += wait(9)) {
    const pan = anywhere();
    crackle(time, Math.random() ** 7, pan);
    // Often a few follow right behind, from the same spot.
    let next = time;
    while (Math.random() < 0.45) {
      next += 0.008 + 0.05 * Math.random();
      crackle(next, 0.25 * Math.random() ** 3, pan);
    }
  }

  for (let time = wait(0.4); time < seconds; time += 0.8 + wait(0.4)) {
    const pan = anywhere() * 0.6;
    addBurst(channels, sampleRate, {
      time,
      frequency: 210 + 170 * Math.random(),
      width: 1.6,
      seconds: 0.07,
      level: 0.95,
      pan,
    });
    crackle(time, 0.5 + 0.35 * Math.random(), pan);
    let next = time;
    for (let size = 0.4; size > 0.02; size *= 0.55 + 0.3 * Math.random()) {
      next += 0.01 + 0.07 * Math.random();
      crackle(next, size * Math.random(), pan);
    }
  }
  return channels;
}

/** An impulse response: a small room of wood. Each call is a different channel. */
export function renderParlour(sampleRate: number) {
  const walls = [0.0043, 0.0071, 0.0118, 0.0167, 0.0229].map(
    (time) => time * (0.9 + 0.2 * Math.random())
  );
  const soften = follow(2800, sampleRate);
  let smoothed = 0;
  return render(sampleRate, 0.45, (time) => {
    const isWall = walls.some(
      (wall) => Math.abs(time - wall) < 0.5 / sampleRate
    );
    const input =
      noise() * Math.exp(-time * 15) * Math.min(1, time * 90) * 0.4 +
      (isWall ? 1 - time * 25 : 0) * 2.5;
    smoothed += (input - smoothed) * soften;
    return smoothed;
  });
}

/**
 * One breath of a purring cat: in, and a little lower, out. Dull and round,
 * because sharper beats would mix with the crackle of the fire into a buzz.
 */
export function renderPurr(sampleRate: number, seconds: number) {
  const soften = follow(210, sampleRate);
  let [soft, softer, softest] = [0, 0, 0];
  return render(sampleRate, seconds, (time) => {
    const breath = (time / seconds) * 2;
    const isIn = breath < 1;
    const swell = Math.sin(Math.PI * (breath % 1)) ** 1.5;
    const beat = 0.5 - 0.5 * Math.cos(2 * Math.PI * (isIn ? 26 : 23) * time);
    const input = noise() * beat ** 2 * swell * (isIn ? 6 : 7);
    soft += (input - soft) * soften;
    softer += (soft - softer) * soften;
    softest += (softer - softest) * soften;
    return softest;
  });
}

/**
 * A piece of snow leaving a roof: a hiss that grows, then soft thumps on the
 * ground.
 */
export function renderSlide(sampleRate: number) {
  const thumps = Array.from({ length: 5 }, () => ({
    at: 0.95 + 0.6 * Math.random(),
    level: 0.35 + 0.5 * Math.random(),
  }));
  const toAir = follow(1700, sampleRate);
  const toDull = follow(230, sampleRate);
  let air = 0;
  let dull = 0;
  let duller = 0;
  return render(sampleRate, 1.9, (time) => {
    const input = noise();
    air += (input - air) * toAir;
    dull += (input - dull) * toDull;
    duller += (dull - duller) * toDull;
    const hiss =
      Math.min(1, time / 0.65) ** 2 * Math.exp(-Math.max(0, time - 0.7) * 3.5);
    const landing = thumps.reduce(
      (sum, { at, level }) =>
        time < at ? sum : sum + level * Math.exp(-(time - at) * 26),
      0
    );
    return (air - dull) * hiss * 0.16 + duller * landing * 3;
  });
}

/** An old hinge: it sticks and slips, faster in the middle of the way. */
export function renderCreak(sampleRate: number) {
  let phase = 0;
  let ring = 0;
  let speed = 0;
  return render(sampleRate, 0.85, (time) => {
    const way = Math.sin((Math.PI * time) / 0.85);
    phase += (34 + 60 * way + 7 * Math.sin(time * 31)) / sampleRate;
    if (phase >= 1) {
      phase -= 1;
      speed += 0.5 + 0.3 * Math.random();
    }
    // The wood rings at one pitch, whatever the hinge does.
    const stiffness = ((2 * Math.PI * (560 + 170 * way)) / sampleRate) ** 2;
    speed -= ring * stiffness + speed * 0.018;
    ring += speed;
    return Math.tanh(ring * 0.05) * way * 0.35;
  });
}

/** The door falling shut. */
export function renderThud(sampleRate: number) {
  let smoothed = 0;
  return render(sampleRate, 0.35, (time) => {
    smoothed += (noise() - smoothed) * 0.12;
    const latch = noise() * Math.exp(-(((time - 0.045) * 260) ** 2)) * 0.25;
    return (
      Math.sin(2 * Math.PI * 82 * time) * Math.exp(-time * 24) * 0.8 +
      smoothed * Math.exp(-time * 45) +
      latch
    );
  });
}

/**
 * A rocket going up: a push, then a hiss that thins out with the distance. As
 * long as the climb.
 */
export function renderRocket(sampleRate: number, seconds: number) {
  const toDull = follow(420, sampleRate);
  let [air, dull, duller] = [0, 0, 0];
  return render(sampleRate, seconds, (time) => {
    const way = time / seconds;
    const input = noise();
    air += (input - air) * follow(2600 + 2600 * way, sampleRate);
    dull += (input - dull) * toDull;
    duller += (dull - duller) * toDull;
    const flutter = 0.8 + 0.2 * Math.sin(2 * Math.PI * (19 + 9 * way) * time);
    const hiss = Math.min(1, time * 14) * (1 - way) ** 1.4 * flutter;
    return (air - dull) * hiss * 0.15 + duller * Math.exp(-time * 16) * 1.5;
  });
}

/** A burst far up: a crack, a thump that sinks, and thunder rolling away. */
export function renderBoom(sampleRate: number) {
  const toCrack = follow(900, sampleRate);
  const toRoll = follow(190, sampleRate);
  let [crack, roll, rolling, turns] = [0, 0, 0, 0];
  return render(sampleRate, 2.2, (time) => {
    const input = noise();
    crack += (input - crack) * toCrack;
    roll += (input - roll) * toRoll;
    rolling += (roll - rolling) * toRoll;
    turns += (44 + 95 * Math.exp(-time * 17)) / sampleRate;
    const thunder =
      Math.exp(-time * 2.6) * (0.75 + 0.25 * Math.sin(time * 23 + 1));
    return (
      Math.tanh(
        crack * Math.exp(-time * 22) * 1.4 +
          Math.sin(2 * Math.PI * turns) * Math.exp(-time * 7) * 1.1 +
          rolling * thunder * 5
      ) * Math.min(1, time * 250)
    );
  });
}
