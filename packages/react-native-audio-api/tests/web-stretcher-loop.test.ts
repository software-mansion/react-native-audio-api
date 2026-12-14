import AudioBufferSourceNodeStretcher from '../src/web-core/custom/wasm-audio-bufffer-source-node-stretcher/AudioBufferSourceNodeStretcher';
import type { AudioBufferSourceOptions } from '../src/types';

jest.mock(
  '../src/web-core/custom/wasm-audio-bufffer-source-node-stretcher/LoadCustomWasm',
  () => ({
    __esModule: true,
    default: () => Promise.resolve(),
    globalWasmPromise: Promise.resolve(),
    globalTag: 'testStretch',
  })
);

// Needs a real ConstantSourceNode, and is not involved in looping.
jest.mock(
  '../src/web-core/custom/wasm-audio-bufffer-source-node-stretcher/AudioStretcherParam',
  () => ({
    __esModule: true,
    default: class {
      getValueAtTime = () => 1;
    },
  })
);

const buffer = {
  duration: 2,
  numberOfChannels: 1,
  getChannelData: () => new Float32Array(1),
};

function createSource(options: AudioBufferSourceOptions = {}) {
  const node = {
    addBuffers: jest.fn(),
    dropBuffers: jest.fn(),
    schedule: jest.fn(),
    start: jest.fn(),
    setOneShot: jest.fn(),
    abandon: jest.fn(),
    addEventListener: jest.fn(),
  };
  (globalThis as any).window = { testStretch: () => node };
  const context = { currentTime: 0, context: {} } as any;
  const source = new AudioBufferSourceNodeStretcher(context, {
    buffer: buffer as any,
    ...options,
  });
  return { source, node };
}

const flush = () => new Promise((resolve) => setTimeout(resolve, 0));

describe('web pitch-corrected buffer source looping', () => {
  it('loops the whole buffer when no loop points are set', async () => {
    const { source, node } = createSource();
    source.loop = true;
    source.start();
    await flush();

    expect(node.schedule).toHaveBeenCalledWith({
      output: 0,
      loopStart: 0,
      loopEnd: 2,
    });
  });

  it('applies the loop options passed to the constructor', async () => {
    const options = { loop: true, loopStart: 0.5, loopEnd: 1.5 };
    const { source, node } = createSource(options);

    expect(source.loop).toBe(true);
    source.start();
    await flush();

    expect(node.schedule).toHaveBeenCalledWith({
      output: 0,
      loopStart: 0.5,
      loopEnd: 1.5,
    });
  });

  it('loops the whole buffer when loop is enabled during playback', async () => {
    const { source, node } = createSource();
    source.start();
    source.loop = true;
    await flush();

    expect(node.schedule).toHaveBeenLastCalledWith({
      loopStart: 0,
      loopEnd: 2,
    });
  });
});
