// With pitch correction a source reads ahead, but nothing may be heard of that: at speed 1 it has to
// be the same as a source without it, whatever is changed and when.
import assert from 'node:assert/strict';
import { describe, test } from 'node:test';

import {
  SAMPLE_RATE,
  assertSameAudio,
  loudestClick,
  lowestLevel,
  quantumAt,
  randomNumbers,
  render,
  toBuffer,
  tone,
} from './audio.mjs';

const CLICK = -70;
const EVENTS_ARRIVE_MS = 15;

// Every frame has its own level, so that any slip shows.
const rising = (seconds, sampleRate) =>
  Float32Array.from(
    { length: Math.round(seconds * sampleRate) },
    (_, i, frames = seconds * sampleRate) =>
      0.05 + (0.8 * i) / frames + 0.05 * Math.sin(i * 0.37)
  );

async function play(options) {
  const {
    pitchCorrection,
    data = rising(0.5, SAMPLE_RATE),
    sampleRate = SAMPLE_RATE,
    rate = 1,
    start = [0],
    stopAt,
    set = {},
    actions = [],
    seconds = 1.2,
  } = options;
  const events = [];
  const [samples] = await render(
    seconds,
    (context) => {
      const source = context.createBufferSource({ pitchCorrection });
      Object.assign(source, set);
      source.playbackRate.value = rate;
      source.buffer = toBuffer(context, { channels: [data], sampleRate });
      source.onended = () => events.push('ended');
      source.onloopended = () => events.push('loop');
      source.connect(context.destination);
      source.start(...start);
      if (stopAt !== undefined) {
        source.stop(stopAt);
      }
      return source;
    },
    actions.map(([time, act]) => [quantumAt(time), act])
  );
  await new Promise((resolve) => setTimeout(resolve, EVENTS_ARRIVE_MS));
  return { samples, events };
}

async function assertSameAsWithout(options, message) {
  const actual = await play({ ...options, pitchCorrection: true });
  const expected = await play({ ...options, pitchCorrection: false });
  assertSameAudio(actual.samples, expected.samples, 1e-3, message);
  assert.deepEqual(actual.events, expected.events, message);
}

const assign = (values) => (source) => Object.assign(source, values);
const detune = (cents) => (source) => {
  source.detune.value = cents;
};

describe('with pitch correction at speed 1, a source equals one without it', () => {
  const loop = { loop: true, loopStart: 0.1, loopEnd: 0.3 };
  const cases = {
    'played through': {},
    'started inside a block, with an offset': { start: [0.0333, 0.1234] },
    'with a duration': { start: [0, 0.1, 0.2003] },
    'stopped': { actions: [[0.2, (source) => source.stop()]] },
    'looping': { set: loop },
    'looping 20 ms': { set: { ...loop, loopEnd: 0.12 } },
    'looping for a duration': { set: loop, start: [0, 0, 0.8] },
    'loop turned on just before the end': {
      actions: [[0.49, assign({ loop: true })]],
    },
    'loopStart moved just before the wrap': {
      set: loop,
      actions: [[0.29, assign({ loopStart: 0.15 })]],
    },
    'loopEnd moved away just before the wrap': {
      set: loop,
      actions: [[0.29, assign({ loopEnd: 0.45 })]],
    },
    'loopEnd moved closer': {
      set: { ...loop, loopEnd: 0.45 },
      actions: [[0.2, assign({ loopEnd: 0.25 })]],
    },
    'loop changed while a duration runs out': {
      set: loop,
      start: [0, 0, 0.5],
      actions: [[0.25, assign({ loopEnd: 0.4 })]],
    },
  };
  for (const [name, options] of Object.entries(cases)) {
    test(name, () => assertSameAsWithout(options, name));
  }

  test('loop turned off shortly before the end', async () => {
    for (const before of [0.1, 0.05, 0.01, 0.004]) {
      const actions = [[0.5 - before, assign({ loop: false })]];
      const options = { set: { loop: true }, actions };
      await assertSameAsWithout(options, `${before} s before`);
    }
  });

  test('loops changed at random times', async () => {
    const random = randomNumbers(5);
    for (let run = 0; run < 40; run++) {
      const sampleRate = random(0, 1) < 0.3 ? 44100 : SAMPLE_RATE;
      const at = (from, to) =>
        Math.round(random(from, to) * sampleRate) / sampleRate;
      const actions = [];
      for (let time = 0.05; actions.length < 3; time += random(0.03, 0.3)) {
        const change = [
          { loop: random(0, 1) < 0.5 },
          { loopEnd: at(0.26, 0.5) },
          { loopStart: at(0, 0.2) },
        ][Math.floor(random(0, 3))];
        actions.push([time, assign(change)]);
      }
      const set = {
        loop: random(0, 1) < 0.7,
        loopStart: at(0, 0.1),
        loopEnd: at(0.12, 0.5),
      };
      const data = rising(0.5, sampleRate);
      const start = [0, random(0, 0.3)];
      const options = { data, sampleRate, set, start, actions };
      await assertSameAsWithout(options, `run ${run}`);
    }
  });
});

describe('with pitch correction at any speed', () => {
  test('the speed is limited to 0-4, and below that the source holds', async () => {
    const actions = [
      [0.1, (source) => (source.playbackRate.value = -1)],
      [
        0.2,
        ({ playbackRate }) => {
          assert.equal(playbackRate.minValue, 0);
          assert.equal(playbackRate.maxValue, 4);
          assert.equal(playbackRate.value, 0);
          playbackRate.value = 1;
        },
      ],
    ];
    const { samples } = await play({ pitchCorrection: true, actions });
    const [heldFrom, heldTo] = [quantumAt(0.1), quantumAt(0.2)];
    assert.ok(samples.subarray(heldFrom, heldTo).every((x) => x === 0));
    // Goes on with the very next sample.
    const played = Float32Array.from([
      ...samples.subarray(0, heldFrom),
      ...samples.subarray(heldTo),
    ]);
    const expected = rising(0.5, SAMPLE_RATE);
    assertSameAudio(played.subarray(0, expected.length), expected, 1e-6);
  });

  test('a loop that changes has no clicks', async () => {
    const random = randomNumbers(3);
    // 440 Hz has a whole number of periods in it, so every jump by that much is inaudible.
    const step = 1200 / SAMPLE_RATE;
    const steps = (from, to) => Math.round(random(from, to)) * step;
    for (let run = 0; run < 25; run++) {
      const rate = random(0.4, 3);
      const actions = [];
      for (let time = 0.05; actions.length < 4; time += random(0.03, 0.2)) {
        const change =
          random(0, 1) < 0.5
            ? { loopEnd: steps(9, 20) }
            : { loopStart: steps(0, 7) };
        actions.push([time, assign(change)]);
      }
      const { samples } = await play({
        pitchCorrection: true,
        data: tone(440, 0.5),
        rate,
        set: { loop: true, loopStart: 2 * step, loopEnd: 18 * step },
        actions,
      });
      assert.ok(loudestClick(samples) < CLICK, `click at ${rate}x`);
      assert.ok(lowestLevel(samples) > 0.9, `hole at ${rate}x`);
    }
  });

  test('a detuned source has no clicks', async () => {
    for (const rate of [0.5, 1, 1.25, 2]) {
      for (const cents of [-1200, -700, -50, 50, 300, 1200]) {
        const { samples } = await play({
          pitchCorrection: true,
          data: tone(440, 2.5),
          rate,
          // Late enough for `loudestClick`, which skips the start of the sound.
          actions: [[0.2, detune(cents)]],
        });
        const message = `at ${rate}x, ${cents} cents`;
        const click = loudestClick(samples);
        assert.ok(click < CLICK, `${click} dB ${message}`);
        // The two pitches are crossfaded, and can partly cancel each other out meanwhile.
        const level = lowestLevel(samples);
        assert.ok(level > 0.7, `level drops to ${level} ${message}`);
      }
    }
  });

  test('changing detune goes on from where the source is', async () => {
    // The pitch of this one rises all the time, so it tells which part is heard.
    const [low, slope] = [300, 200];
    const data = Float32Array.from({ length: 3 * SAMPLE_RATE }, (_, i) => {
      const t = i / SAMPLE_RATE;
      return 0.5 * Math.sin(2 * Math.PI * (low + (slope * t) / 2) * t);
    });
    const positionAt = (samples, time, cents) => {
      const from = Math.round((time - 0.05) * SAMPLE_RATE);
      const crossings = [];
      for (let i = from; i < from + 0.1 * SAMPLE_RATE; i++) {
        const [a, b] = [samples[i - 1], samples[i]];
        if (a < 0 && b >= 0) {
          crossings.push(i - b / (b - a));
        }
      }
      const periods = crossings.length - 1;
      const pitch = (periods / (crossings.at(-1) - crossings[0])) * SAMPLE_RATE;
      return (pitch / 2 ** (cents / 1200) - low) / slope;
    };
    // The search for a matching wave can lead this far from the exact position.
    const REACH = 0.045;
    for (const [from, to] of [
      [0, 1200],
      [0, -1200],
      [700, -700],
    ]) {
      const { samples } = await play({
        pitchCorrection: true,
        data,
        actions: [
          [0.003, detune(from)],
          [0.6, detune(to)],
        ],
      });
      for (const time of [0.7, 1]) {
        const off = positionAt(samples, time, to) - time;
        assert.ok(Math.abs(off) < REACH, `${from} to ${to}: ${off} s off`);
      }
    }
  });
});

describe('ended fires in the quantum that plays the last sound', () => {
  const QUANTUM = 128;
  const seconds = (frames) => frames / SAMPLE_RATE;
  const loop = { loop: true, loopEnd: seconds(3000) };
  // `end` is where the sound ends. A stop time belongs to the quantum that starts at it, so on the
  // edge between two it is `stoppedAt` that counts.
  const cases = {
    'played through': { end: 9000 },
    'played through to the edge of a quantum': { frames: 9088, end: 9088 },
    'at 0.6x': { rate: 0.6, end: 15000 },
    'at 1.5x': { rate: 1.5, end: 6000 },
    'at 4x': { rate: 4, end: 2250 },
    'shorter than a quantum': { frames: 50, end: 50 },
    'started inside a quantum': { start: [seconds(1000)], end: 10000 },
    'with a duration': { start: [0, 0, seconds(5000)], end: 5000 },
    'looping for a duration': {
      set: loop,
      start: [0, 0, seconds(7000)],
      end: 7000,
    },
    'stopped inside a quantum': { stop: 5000, end: 5000 },
    'stopped inside a quantum at 1.5x': { stop: 5000, rate: 1.5, end: 5000 },
    'stopped at the edge of a quantum': {
      stop: 5120,
      end: 5120,
      stoppedAt: 5120,
    },
    'stopped at once': {
      actions: [[seconds(2560), (source) => source.stop()]],
      end: 2560,
      stoppedAt: 2560,
    },
    'loop turned off': {
      set: { loop: true },
      actions: [[seconds(7680), assign({ loop: false })]],
      end: 9000,
    },
    'faster on the way': {
      actions: [[seconds(3840), (source) => (source.playbackRate.value = 2)]],
      end: 6420,
    },
  };

  for (const [name, options] of Object.entries(cases)) {
    test(name, async () => {
      const { frames = 9000, stop, end, stoppedAt = end - 1 } = options;
      const lastQuantum = Math.floor(stoppedAt / QUANTUM) + 1;
      for (const pitchCorrection of [false, true]) {
        const playFor = (quanta) =>
          play({
            data: rising(seconds(frames), SAMPLE_RATE),
            ...options,
            pitchCorrection,
            stopAt: stop === undefined ? undefined : seconds(stop),
            seconds: seconds(quanta * QUANTUM),
            actions: (options.actions ?? []).filter(
              ([time]) => time < seconds(quanta * QUANTUM)
            ),
          });
        const message = `pitch correction ${pitchCorrection}`;
        if (lastQuantum > 1) {
          const before = await playFor(lastQuantum - 1);
          assert.ok(!before.events.includes('ended'), `${message}: too early`);
        }
        const { samples, events } = await playFor(lastQuantum);
        assert.ok(events.includes('ended'), `${message}: too late`);
        const lastSound = samples.findLastIndex((x) => x !== 0);
        assert.equal(lastSound, end - 1, `${message}: the last sound`);
      }
    });
  }
});
