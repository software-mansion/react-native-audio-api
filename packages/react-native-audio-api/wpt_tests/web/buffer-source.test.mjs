// What neither WPT nor the engine tests cover, because only the web has it.
import assert from 'node:assert/strict';
import { describe, test } from 'node:test';

import AudioContext from '../../lib/module/web-core/AudioContext.web.js';
import { isEngineReady } from '../../lib/module/web-core/engine/index.js';
import OfflineAudioContext from '../../lib/module/web-core/OfflineAudioContext.web.js';

const SAMPLE_RATE = 48000;

// Never repeats, so a sample from the wrong place does not match.
const chirp = (seconds) =>
  Float32Array.from({ length: Math.round(seconds * SAMPLE_RATE) }, (_, i) => {
    const time = i / SAMPLE_RATE;
    return 0.4 * Math.cos(2 * Math.PI * (200 * time + 150 * time * time));
  });

function createSource(context, samples, options) {
  const source = context.createBufferSource(options);
  const buffer = context.createBuffer(1, samples.length, SAMPLE_RATE);
  buffer.copyToChannel(samples, 0);
  source.buffer = buffer;
  source.connect(context.destination);
  return source;
}

const waitFor = (milliseconds) =>
  new Promise((resolve) => setTimeout(resolve, milliseconds));

test('a long buffer is played in full', async () => {
  const samples = chirp(12);
  const context = new OfflineAudioContext(1, samples.length, SAMPLE_RATE);
  createSource(context, samples, { pitchCorrection: true }).start();
  const output = (await context.startRendering()).getChannelData(0);
  assert.equal(
    output.findIndex((sample, i) => sample !== samples[i]),
    -1
  );
});

test('samples are read from the right place at any speed, backwards and in loops', async () => {
  // Every sample is its own position, so what comes out is where it was read.
  const length = 30_000;
  const samples = Float32Array.from({ length }, (_, i) => i / length);
  for (const rate of [1, 0.7, 2.3, 60, -1, -0.7, -2.3, -60]) {
    for (const [loopStart, loopEnd] of [
      [],
      [0, length],
      [9_000, 9_100],
      [2_000, 25_000],
    ]) {
      const context = new OfflineAudioContext(1, 20_000, SAMPLE_RATE);
      const source = createSource(context, samples);
      source.playbackRate.value = rate;
      source.loop = loopEnd !== undefined;
      source.loopStart = (loopStart ?? 0) / SAMPLE_RATE;
      source.loopEnd = (loopEnd ?? 0) / SAMPLE_RATE;
      const first = loopStart ?? 0;
      const last = (loopEnd ?? length) - 1;
      let position = rate > 0 ? first : last;
      source.start(0, position / SAMPLE_RATE);
      const output = (await context.startRendering()).getChannelData(0);
      for (let i = 0; i < output.length; i++) {
        // Between the two ends of the loop, a mix of both is heard.
        if (position >= first && position <= last) {
          const heard = output[i] * length;
          assert.ok(
            Math.abs(heard - position) < 0.1,
            `${rate}x, loop ${loopStart}-${loopEnd}, frame ${i}: ${heard} instead of ${position}`
          );
        }
        position += Math.fround(rate);
        if (source.loop) {
          while (position >= last + 1) {
            position -= last + 1 - first;
          }
          while (position < first) {
            position += last + 1 - first;
          }
        } else if (position < 0 || position > last) {
          break;
        }
      }
    }
  }
});

test('creating a source throws where the browser has no AudioWorklet', () => {
  const context = new OfflineAudioContext(1, 128, SAMPLE_RATE);
  Object.defineProperty(context.context, 'audioWorklet', { value: undefined });
  let error;
  try {
    context.createBufferSource();
  } catch (e) {
    error = e;
  }
  assert.equal(error?.name, 'NotSupportedError');
});

test('the engine loads where blob: addresses are refused, as in a file', async () => {
  const context = new OfflineAudioContext(1, 128, SAMPLE_RATE);
  const { audioWorklet } = context.context;
  const addModule = audioWorklet.addModule.bind(audioWorklet);
  audioWorklet.addModule = (url) =>
    url.startsWith('blob:') ? Promise.reject(new Error()) : addModule(url);
  createSource(context, new Float32Array(128).fill(0.5)).start();
  const output = (await context.startRendering()).getChannelData(0);
  assert.equal(output[0], 0.5);
});

test('hundreds of offline contexts can render one after another', async () => {
  const samples = chirp(0.01);
  for (let i = 0; i < 300; i++) {
    const context = new OfflineAudioContext(1, samples.length, SAMPLE_RATE);
    createSource(context, samples).start();
    const loop = createSource(context, new Float32Array(100));
    loop.loop = true;
    loop.start();
    const output = (await context.startRendering()).getChannelData(0);
    assert.equal(output[100], samples[100], `context ${i}`);
    // Neither the loop nor a source that comes too late may keep the engine.
    createSource(context, samples).start();
  }
});

test('pieces scheduled one after another join up like one source', async () => {
  const samples = chirp(1);
  const piece = 4800;
  const context = new OfflineAudioContext(1, samples.length, SAMPLE_RATE);
  for (let at = 0; at < samples.length; at += piece) {
    createSource(context, samples.slice(at, at + piece), {
      pitchCorrection: true,
    }).start(at / SAMPLE_RATE);
  }
  const output = (await context.startRendering()).getChannelData(0);
  assert.equal(
    output.findIndex((sample, i) => sample !== samples[i]),
    -1
  );
});

test('the position is reported at the interval that was set', async () => {
  const context = new OfflineAudioContext(1, SAMPLE_RATE, SAMPLE_RATE);
  const source = createSource(context, chirp(2), { pitchCorrection: true });
  const positions = [];
  source.playbackRate.value = 1.5;
  source.onpositionchangedInterval = 200;
  source.onpositionchanged = ({ value }) => positions.push(value);
  source.start();
  await context.startRendering();
  await waitFor(100);
  assert.equal(positions.length, 4);
  positions.forEach((position, i) => {
    const expected = (i + 1) * 0.2 * 1.5;
    assert.ok(
      Math.abs(position - expected) < 0.03,
      `${position} instead of ${expected}`
    );
  });
});

describe('live', () => {
  // The first sound of a source and when it comes, in seconds after `start()` or `when`.
  async function playLive(context, ahead, options) {
    const raw = context.context;
    const tapSource = `registerProcessor('tap', class extends AudioWorkletProcessor {
      process([input]) {
        const at = input[0]?.findIndex((sample) => sample !== 0) ?? -1;
        if (at < 0) return true;
        this.port.postMessage([(currentFrame + at) / sampleRate, input[0][at]]);
        return false;
      }
    })`;
    if (!context.hasTap) {
      const url = URL.createObjectURL(
        new Blob([tapSource], { type: 'text/javascript' })
      );
      await raw.audioWorklet.addModule(url);
      context.hasTap = true;
    }
    const tap = new globalThis.AudioWorkletNode(raw, 'tap');
    tap
      .connect(new globalThis.GainNode(raw, { gain: 0 }))
      .connect(raw.destination);
    const source = createSource(context, chirp(0.1), options);
    source.disconnect();
    source.connect({ context, node: tap });
    const heard = new Promise((resolve) => {
      tap.port.onmessage = ({ data }) => resolve(data);
    });
    const when = context.currentTime + ahead;
    source.start(ahead > 0 ? when : 0);
    const [time, sample] = await heard;
    tap.disconnect();
    return { delay: time - when, sample };
  }

  for (const pitchCorrection of [false, true]) {
    test(`a source starts at once and on its first sample, pitch correction ${pitchCorrection}`, async () => {
      const context = new AudioContext({ sampleRate: SAMPLE_RATE });
      await context.resume();
      for (const ahead of [0, 0, 0, 0.2, 0.2]) {
        const { delay, sample } = await playLive(context, ahead, {
          pitchCorrection,
        });
        assert.equal(sample, chirp(0.001)[0]);
        // Chrome's currentFrame can be some blocks late, and with it the tap.
        const allowed = ahead > 0 ? 0.01 : 0.05;
        assert.ok(
          delay > -0.03 && delay < allowed,
          `${delay * 1000} ms, ${ahead} s ahead`
        );
      }
      await context.close();
    });
  }

  test('the engine is ready once resume() is done', async () => {
    for (let i = 0; i < 10; i++) {
      const context = new AudioContext({ sampleRate: SAMPLE_RATE });
      await context.resume();
      assert.ok(isEngineReady(context.context), `context ${i}`);
      await context.close();
    }
  });

  test('a source started before the engine has loaded loses nothing', async () => {
    const context = new AudioContext({ sampleRate: SAMPLE_RATE });
    const source = createSource(context, chirp(0.2));
    const ended = new Promise((resolve) => {
      source.onended = resolve;
    });
    const from = performance.now();
    source.start();
    await ended;
    assert.ok(performance.now() - from > 190, 'ended too early');
    await context.close();
  });
});

test('a buffer that is set right after start() is played', async () => {
  const context = new OfflineAudioContext(1, 1000, SAMPLE_RATE);
  const source = context.createBufferSource();
  source.connect(context.destination);
  source.start();
  const buffer = context.createBuffer(1, 1000, SAMPLE_RATE);
  buffer.getChannelData(0).fill(0.5);
  source.buffer = buffer;
  const output = (await context.startRendering()).getChannelData(0);
  assert.ok(output.every((sample) => sample === 0.5));
});
