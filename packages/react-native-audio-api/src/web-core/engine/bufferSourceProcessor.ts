export const PROCESSOR_NAME = 'rnaa-buffer-source';

/** What can change while a source plays. Sent whole with every change. */
export interface SourceState {
  /** In seconds of context time. */
  stopTime: number;
  loop: boolean;
  loopStart: number;
  loopEnd: number;
  /** Output frames between two position events, 0 for none. */
  positionInterval: number;
}

export interface SourceOptions extends SourceState {
  numberOfChannels: number;
  length: number;
  bufferSampleRate: number;
  pitchCorrection: boolean;
  when: number;
  offset: number;
  /** Negative when the source plays to its end. */
  duration: number;
  /** One array per channel. Those of a long buffer follow in a message. */
  samples: Float32Array[] | null;
}

export type MessageToProcessor =
  | { samples: Float32Array[] }
  | { state: SourceState }
  | 'release';

export type MessageFromProcessor =
  /** The samples, or a change of the state. */
  'arrived' | 'released' | 'loopended' | 'ended' | { position: number };

/**
 * Runs in the AudioWorkletGlobalScope, which has no `atob`, `fetch` or shared
 * modules. That is why it is one string, with the WebAssembly in it.
 *
 * All sources of a context share one instance, because browsers reserve
 * gigabytes of address space for each. It exists only while there are sources:
 * its memory never shrinks, and Chrome keeps finished offline contexts for
 * long, with room for about a hundred instances.
 */
export const processorSource = (wasmBase64: string): string => `
const decode = (text) => {
  const alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  const values = new Uint8Array(128);
  for (let i = 0; i < 64; i++) values[alphabet.charCodeAt(i)] = i;
  const end = text.indexOf('=') < 0 ? text.length : text.indexOf('=');
  const bytes = new Uint8Array(Math.floor(end * 3 / 4));
  for (let i = 0, at = 0, bits = 0, held = 0; i < end; i++) {
    held = (held << 6) | values[text.charCodeAt(i)];
    bits += 6;
    if (bits >= 8) { bits -= 8; bytes[at++] = held >> bits; }
  }
  return bytes;
};
const wasm = new WebAssembly.Module(decode('${wasmBase64}'));

const instantiate = () => {
  const env = {
    loadSamples: (source, channel, offset, frames, address) =>
      view(address, frames).set(samplesOf.get(source)[channel].subarray(offset, offset + frames)),
    // Called when the memory grows. We look at it anew every time anyway.
    emscripten_notify_memory_growth: () => {},
  };
  const { exports } = new WebAssembly.Instance(wasm, { env });
  exports._initialize();
  return exports;
};
let engine = null;
// By source, one array per channel. C++ fetches some of them whenever it needs more.
const samplesOf = new Map();
let sourceCount = 0;
// Made anew every time, because the memory moves when it grows.
const view = (address, length) => new Float32Array(engine.memory.buffer, address, length);

registerProcessor('${PROCESSOR_NAME}', class extends AudioWorkletProcessor {
  static get parameterDescriptors() {
    // Both get their value from a ConstantSourceNode, on top of this 0.
    return ['playbackRate', 'detune'].map((name) => ({ name, defaultValue: 0, automationRate: 'k-rate' }));
  }

  constructor({ processorOptions: options }) {
    super();
    const { numberOfChannels, length, bufferSampleRate, pitchCorrection, when, offset, duration } = options;
    engine ??= instantiate();
    sourceCount++;
    this.source = engine.create(sampleRate, numberOfChannels, length, bufferSampleRate, pitchCorrection);
    this.outputChannels = Array.from({ length: numberOfChannels }, (_, channel) => engine.outputChannel(this.source, channel));
    this.nextFrame = 0;
    this.startFrame = Math.floor(0.5 + when * sampleRate);
    this.framesSincePosition = 0;
    this.port.onmessage = ({ data }) => this.receive(data);
    this.update(options);
    engine.start(this.source, offset, duration);
    if (options.samples) this.receive(options);
  }

  receive(message) {
    if (message === 'release') {
      this.destroy();
      this.port.postMessage('released');
    } else {
      if (message.state) this.update(message.state);
      else if (this.source) samplesOf.set(this.source, message.samples);
      this.port.postMessage('arrived');
    }
  }

  update({ stopTime, loop, loopStart, loopEnd, positionInterval }) {
    this.stopFrame = stopTime === Infinity ? Infinity : Math.floor(0.5 + stopTime * sampleRate);
    this.positionInterval = positionInterval;
    if (this.source) engine.setLoop(this.source, loop, loopStart, loopEnd);
  }

  destroy() {
    if (!this.source) return;
    engine.destroy(this.source);
    samplesOf.delete(this.source);
    this.source = 0;
    sourceCount--;
    if (sourceCount === 0) engine = null;
  }

  end() {
    this.destroy();
    this.port.postMessage('ended');
    this.port.close();
    return false;
  }

  process(_, [output], { playbackRate, detune }) {
    if (!this.source) return false;
    // Chrome sometimes updates currentFrame a block late, which would start a source late.
    const from = Math.max(currentFrame, this.nextFrame);
    const to = this.nextFrame = from + output[0].length;
    const start = Math.max(this.startFrame, from);
    const stop = Math.min(this.stopFrame, to);
    if (this.stopFrame <= start) {
      return this.stopFrame < to ? this.end() : true;
    }
    if (start >= to || !samplesOf.has(this.source)) {
      return true;
    }
    const frames = stop - start;
    const pitchFactor = Math.fround(2 ** (detune[0] / 1200));
    const hasEnded = engine.render(this.source, frames, playbackRate[0], pitchFactor);
    output.forEach((channel, i) => channel.set(view(this.outputChannels[i], frames), start - from));
    for (let loops = engine.takeLoops(this.source); loops > 0; loops--) {
      this.port.postMessage('loopended');
    }
    if (this.positionInterval > 0) {
      if (this.framesSincePosition > this.positionInterval) {
        this.port.postMessage({ position: engine.getTime(this.source) });
        this.framesSincePosition = 0;
      }
      this.framesSincePosition += frames;
    }
    return hasEnded || stop < to ? this.end() : true;
  }
});
`;
