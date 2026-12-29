// Renders audio through the TS API and the real C++ engine, and looks for clicks in it.
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const { OfflineAudioContext } = createRequire(import.meta.url)('../index.js');

export const SAMPLE_RATE = 48000;
const QUANTUM = 128;

// The first quantum that starts at `seconds` or later.
export const quantumAt = (seconds) =>
  Math.ceil(Math.round(seconds * SAMPLE_RATE) / QUANTUM) * QUANTUM;

// `build` sets up the graph and returns what `actions` get: `[frame, run]` pairs, run while the render
// is there. Resolves to one Float32Array per channel.
export async function render(seconds, build, actions = [], channels = 1) {
  const context = new OfflineAudioContext(
    channels,
    Math.round(seconds * SAMPLE_RATE),
    SAMPLE_RATE
  );
  const subject = build(context);
  const byFrame = new Map();
  for (const [frame, run] of actions) {
    byFrame.set(frame, [...(byFrame.get(frame) ?? []), run]);
  }
  for (const [frame, atOnce] of byFrame) {
    context.suspend(frame / SAMPLE_RATE).then(() => {
      atOnce.forEach((run) => run(subject, context));
      context.resume();
    });
  }
  const result = await context.startRendering();
  return Array.from({ length: channels }, (_, channel) =>
    result.getChannelData(channel).slice()
  );
}

export const tone = (frequency, seconds) =>
  Float32Array.from(
    { length: Math.round(seconds * SAMPLE_RATE) },
    (_, i) => 0.5 * Math.sin((2 * Math.PI * frequency * i) / SAMPLE_RATE)
  );

export function toBuffer(context, { channels, sampleRate }) {
  const buffer = context.createBuffer(
    channels.length,
    channels[0].length,
    sampleRate
  );
  channels.forEach((data, channel) => buffer.copyToChannel(data, channel));
  return buffer;
}

// The same numbers on every run.
export function randomNumbers(seed) {
  let state = seed;
  return (from, to) => {
    state = (state * 48271) % 2147483647;
    return from + ((to - from) * state) / 2147483647;
  };
}

export const toDecibels = (level) => 20 * Math.log10(Math.max(level, 1e-9));

// What is above 4 kHz. A low tone has nothing there, so anything found is a click.
function highPass(samples) {
  let signal = Float64Array.from(samples);
  // Eighth order Butterworth.
  for (const quality of [0.5098, 0.6013, 0.9, 2.5629]) {
    const angle = (2 * Math.PI * 4000) / SAMPLE_RATE;
    const alpha = Math.sin(angle) / (2 * quality);
    const cosine = Math.cos(angle);
    const scale = 1 + alpha;
    const b = (1 + cosine) / 2 / scale;
    const a1 = (-2 * cosine) / scale;
    const a2 = (1 - alpha) / scale;
    let [x1, x2, y1, y2] = [0, 0, 0, 0];
    signal = signal.map((x) => {
      const y = b * x - 2 * b * x1 + b * x2 - a1 * y1 - a2 * y2;
      [x2, x1, y2, y1] = [x1, x, y1, y];
      return y;
    });
  }
  return signal;
}

// Skips the start of the sound, which is a click of its own.
const ONSET_FRAMES = 1500;

// The loudest click in a tone between two frames, in dBFS.
export function loudestClick(samples, from = 0, to = samples.length) {
  const high = highPass(samples.subarray(from, to)).subarray(ONSET_FRAMES);
  return toDecibels(high.reduce((max, x) => Math.max(max, Math.abs(x)), 0));
}

// The quietest 10 ms of a tone, where 1 is its usual level.
export function lowestLevel(samples, from = 0, to = samples.length) {
  const size = SAMPLE_RATE / 100;
  let lowest = Infinity;
  for (let at = from; at + size <= to; at += QUANTUM) {
    const power = samples
      .subarray(at, at + size)
      .reduce((sum, x) => sum + x * x, 0);
    lowest = Math.min(lowest, Math.sqrt((power / size) * 2) / 0.5);
  }
  return lowest;
}

// Fails with the first frame that differs by more than `tolerance`.
export function assertSameAudio(actual, expected, tolerance, message = '') {
  assert.equal(actual.length, expected.length, `${message}: length`);
  const frame = actual.findIndex(
    (x, i) => !(Math.abs(x - expected[i]) <= tolerance)
  );
  assert.equal(
    frame,
    -1,
    `${message}: frame ${frame} is ${actual[frame]}, not ${expected[frame]}`
  );
}
