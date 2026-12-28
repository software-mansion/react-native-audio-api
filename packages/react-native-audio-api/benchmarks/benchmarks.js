// Runs in Node on our engine (run.mjs) and in a browser on its own (index.html), so it sticks to
// what both have: standard Web Audio, no imports.

const SAMPLE_RATE = 48000;
const SECONDS = 5;

function addOscillators(ctx, automate = () => {}) {
  for (let i = 0; i < 50; i++) {
    const osc = ctx.createOscillator();
    osc.type = 'sawtooth';
    osc.frequency.value = 100 + i * 7;
    automate(osc.frequency, i, osc);
    osc.connect(ctx.destination);
    osc.start();
  }
}

function addLfo(ctx, amount) {
  const lfo = ctx.createOscillator();
  const depth = ctx.createGain();
  lfo.frequency.value = 5;
  depth.gain.value = amount;
  lfo.start();
  return lfo.connect(depth);
}

function createNoise(ctx, seconds, channels = 1) {
  const buffer = ctx.createBuffer(channels, seconds * SAMPLE_RATE, SAMPLE_RATE);
  // Seeded, so every engine and every run gets the same samples.
  let seed = 1;
  for (let channel = 0; channel < channels; channel++) {
    const samples = new Float32Array(buffer.length);
    for (let i = 0; i < samples.length; i++) {
      seed = (seed * 16807) % 2147483647;
      samples[i] = (seed / 1073741823.5 - 1) * 0.2;
    }
    buffer.copyToChannel(samples, channel);
  }
  return buffer;
}

function addSource(ctx, buffer, playbackRate = 1) {
  const source = ctx.createBufferSource();
  source.buffer = buffer;
  source.loop = true;
  source.playbackRate.value = playbackRate;
  source.start();
  return source;
}

function addChain(ctx, length, createNode) {
  let last = addSource(ctx, createNoise(ctx, 1));
  for (let i = 0; i < length; i++) {
    last = last.connect(createNode(i));
  }
  last.connect(ctx.destination);
}

const benchmarks = {
  // Sources

  '50 oscillators, steady': (ctx) => addOscillators(ctx),

  '100 buffer sources': (ctx) => {
    const noise = createNoise(ctx, 1);
    for (let i = 0; i < 100; i++) {
      addSource(ctx, noise).connect(ctx.destination);
    }
  },

  '50 buffer sources at 0.9x': (ctx) => {
    const noise = createNoise(ctx, 1);
    for (let i = 0; i < 50; i++) {
      addSource(ctx, noise, 0.9).connect(ctx.destination);
    }
  },

  '50 buffer sources at 1.5x': (ctx) => {
    const noise = createNoise(ctx, 1);
    for (let i = 0; i < 50; i++) {
      addSource(ctx, noise, 1.5).connect(ctx.destination);
    }
  },

  '50 buffer sources at -0.9x': (ctx) => {
    const noise = createNoise(ctx, 1);
    for (let i = 0; i < 50; i++) {
      addSource(ctx, noise, -0.9).connect(ctx.destination);
    }
  },

  '50 buffer sources at 0.9x, start() with a duration': (ctx) => {
    const noise = createNoise(ctx, 1);
    for (let i = 0; i < 50; i++) {
      const source = ctx.createBufferSource();
      source.buffer = noise;
      source.loop = true;
      source.playbackRate.value = 0.9;
      source.start(0, 0, SECONDS);
      source.connect(ctx.destination);
    }
  },

  '100 short notes per second, 10 at a time': (ctx) => {
    const noise = createNoise(ctx, 1);
    for (let i = 0; i < SECONDS * 100; i++) {
      const source = ctx.createBufferSource();
      source.buffer = noise;
      source.connect(ctx.destination);
      source.start(i / 100, 0, 0.1);
    }
  },

  // Params. The oscillators are those of the steady case, so the extra time is the cost of a moving
  // pitch.

  '50 oscillators, 8 notes per second': (ctx) =>
    addOscillators(ctx, (frequency, i) => {
      for (let note = 0; note < SECONDS * 8; note++) {
        frequency.setValueAtTime(100 + i * 7 + (note % 12) * 20, note / 8);
      }
    }),

  '50 oscillators, LFO vibrato': (ctx) => {
    const lfo = addLfo(ctx, 6);
    addOscillators(ctx, (frequency) => lfo.connect(frequency));
  },

  '50 oscillators, exponential glide': (ctx) =>
    addOscillators(ctx, (frequency) =>
      frequency.exponentialRampToValueAtTime(2000, SECONDS)
    ),

  '50 oscillators, LFO on detune': (ctx) => {
    const lfo = addLfo(ctx, 50);
    addOscillators(ctx, (_, i, osc) => lfo.connect(osc.detune));
  },

  '50 gains, setTargetAtTime envelopes': (ctx) => {
    const source = addSource(ctx, createNoise(ctx, 1));
    for (let i = 0; i < 50; i++) {
      const gain = ctx.createGain();
      gain.gain.value = 0;
      for (let time = 0; time < SECONDS; time += 0.5) {
        gain.gain.setTargetAtTime(0.02, time, 0.02);
        gain.gain.setTargetAtTime(0, time + 0.25, 0.1);
      }
      source.connect(gain).connect(ctx.destination);
    }
  },

  '50 gains, setValueCurveAtTime envelopes': (ctx) => {
    const source = addSource(ctx, createNoise(ctx, 1));
    const curve = Float32Array.from(
      { length: 64 },
      (_, i) => 0.02 * Math.sin((Math.PI * i) / 63)
    );
    for (let i = 0; i < 50; i++) {
      const gain = ctx.createGain();
      for (let note = 0; note < SECONDS * 2; note++) {
        gain.gain.setValueCurveAtTime(curve, note / 2, 0.45);
      }
      source.connect(gain).connect(ctx.destination);
    }
  },

  '50 biquads, LFO on cutoff': (ctx) => {
    const lfo = addLfo(ctx, 400);
    const source = addSource(ctx, createNoise(ctx, 1));
    for (let i = 0; i < 50; i++) {
      const filter = ctx.createBiquadFilter();
      filter.frequency.value = 500 + i * 50;
      lfo.connect(filter.frequency);
      source.connect(filter).connect(ctx.destination);
    }
  },

  // Effects

  '100 chained gains': (ctx) =>
    addChain(ctx, 100, () => {
      const gain = ctx.createGain();
      gain.gain.value = 0.99;
      return gain;
    }),

  '50 chained biquads': (ctx) =>
    addChain(ctx, 50, (i) => {
      const filter = ctx.createBiquadFilter();
      filter.frequency.value = 500 + i * 50;
      return filter;
    }),

  // Scenes: realistic mixes of the above

  '32-voice synth': (ctx) => {
    for (let i = 0; i < 32; i++) {
      const osc = ctx.createOscillator();
      const filter = ctx.createBiquadFilter();
      const gain = ctx.createGain();
      osc.type = 'sawtooth';
      osc.frequency.value = 80 + i * 11;
      for (let time = 0; time < SECONDS; time += 0.5) {
        filter.frequency.setValueAtTime(4000, time);
        filter.frequency.linearRampToValueAtTime(200, time + 0.45);
        gain.gain.setValueAtTime(0.2, time);
        gain.gain.linearRampToValueAtTime(0, time + 0.45);
      }
      osc.connect(filter).connect(gain).connect(ctx.destination);
      osc.start();
    }
  },

  '16-voice subtractive synth, setTargetAtTime envelopes': (ctx) => {
    for (let i = 0; i < 16; i++) {
      const osc = ctx.createOscillator();
      const filter = ctx.createBiquadFilter();
      const gain = ctx.createGain();
      osc.type = 'sawtooth';
      osc.frequency.value = 80 + i * 11;
      filter.Q.value = 10;
      for (let note = 0; note < SECONDS * 8; note++) {
        const time = note / 8;
        filter.frequency.setValueAtTime(200, time);
        filter.frequency.setTargetAtTime(3500, time, 0.03);
        gain.gain.setValueAtTime(0.1, time);
        gain.gain.setTargetAtTime(0, time, 0.05);
      }
      osc.connect(filter).connect(gain).connect(ctx.destination);
      osc.start();
    }
  },

  'Granular synthesis, 200 grains per second': (ctx) => {
    const noise = createNoise(ctx, 1);
    for (let i = 0; i < SECONDS * 200; i++) {
      const time = i / 200;
      const grain = ctx.createBufferSource();
      const envelope = ctx.createGain();
      grain.buffer = noise;
      grain.playbackRate.value = 2 ** ((i % 12) / 12);
      envelope.gain.setValueAtTime(0, time);
      envelope.gain.linearRampToValueAtTime(0.5, time + 0.05);
      envelope.gain.linearRampToValueAtTime(0, time + 0.1);
      grain.connect(envelope).connect(ctx.destination);
      // Steps of the golden ratio scatter the grains over the buffer, the same way on every run.
      grain.start(time, (i * 0.618) % 0.8, 0.2);
    }
  },

  '16-track mixer': (ctx) => {
    const reverb = ctx.createConvolver();
    reverb.buffer = createNoise(ctx, 2, 2);
    reverb.connect(ctx.destination);
    for (let i = 0; i < 16; i++) {
      let last = addSource(ctx, createNoise(ctx, 1, 2));
      for (const [type, frequency] of [
        ['lowshelf', 200],
        ['peaking', 1000],
        ['highshelf', 5000],
      ]) {
        const eq = ctx.createBiquadFilter();
        eq.type = type;
        eq.frequency.value = frequency;
        eq.gain.value = 3;
        last = last.connect(eq);
      }
      const panner = ctx.createStereoPanner();
      const volume = ctx.createGain();
      const send = ctx.createGain();
      panner.pan.value = i / 7.5 - 1;
      volume.gain.value = 0.1;
      send.gain.value = 0.2;
      last.connect(panner).connect(volume).connect(ctx.destination);
      volume.connect(send).connect(reverb);
    }
  },
};

/**
 * Renders one benchmark offline and times only the rendering, not building the
 * graph.
 *
 * @param {typeof OfflineAudioContext} OfflineContext The engine to measure
 * @param {string} name Key of `benchmarks`
 * @param {number} runs How many times to render
 * @returns {Promise<{ time: number; loudness: number }>} Milliseconds of the
 *   fastest render, and the RMS of the rendered audio
 */
async function measure(OfflineContext, name, runs) {
  // The fastest render, not the median: other work on the machine only ever adds time. Comparing
  // identical builds on a busy Mac with a 10% limit, medians reported a false slowdown 24% of the
  // time and the fastest render 2%.
  let time = Infinity;
  let rendered;
  for (let i = 0; i < runs; i++) {
    const ctx = new OfflineContext(2, SECONDS * SAMPLE_RATE, SAMPLE_RATE);
    benchmarks[name](ctx);
    const start = performance.now();
    rendered = await ctx.startRendering();
    time = Math.min(time, performance.now() - start);
  }
  const samples = rendered.getChannelData(0);
  let energy = 0;
  for (let i = 0; i < samples.length; i++) {
    energy += samples[i] * samples[i];
  }
  return { time, loudness: Math.sqrt(energy / samples.length) };
}

if (typeof module !== 'undefined') {
  module.exports = { SECONDS, benchmarks, measure };
}
