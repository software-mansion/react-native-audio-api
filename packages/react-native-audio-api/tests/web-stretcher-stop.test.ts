/// <reference types="node" />
import { readFileSync } from 'fs';
import { join } from 'path';
import { runInNewContext } from 'vm';

const SAMPLE_RATE = 48000;

// The worklet module runs inside AudioWorkletGlobalScope, so evaluate just the
// processor class against a fake scope and a fake WASM module.
async function createProcessor(outputLatencySamples = 0) {
  const code = readFileSync(
    join(
      __dirname,
      '../src/web-core/custom/wasm-audio-bufffer-source-node-stretcher/signalsmithStretch/SignalsmithStretch.mjs'
    ),
    'utf8'
  );
  const register = code.match(
    /^function registerWorkletProcessor\([\s\S]*?^\}/m
  )![0];

  const scope = { currentTime: 0 };
  const heap = new Uint8Array(65536);
  const wasmModule = {
    HEAP8: heap,
    _main: () => {},
    _presetDefault: () => {},
    _inputLatency: () => 0,
    _outputLatency: () => outputLatencySamples,
    _setBuffers: () => 0,
    _setTransposeSemitones: () => {},
    _seek: () => {},
    _process: () => {},
  };

  let Processor: any;
  const globals = Object.assign(scope, {
    sampleRate: SAMPLE_RATE,
    AudioWorkletProcessor: class {
      port = { postMessage: () => {}, onmessage: null };
    },
    registerProcessor: (_name: string, processor: unknown) => {
      Processor = processor;
    },
    Module: () => Promise.resolve(wasmModule),
  });
  runInNewContext(`(${register})(Module, 'test')`, globals);

  const processor = new Processor({ processorOptions: {} });
  await new Promise((resolve) => setTimeout(resolve, 0));

  const call = (method: string, ...args: unknown[]) =>
    processor.port.onmessage({ data: [0, method, ...args] });
  const process = () =>
    processor.process([[]], [[new Float32Array(128), new Float32Array(128)]]);
  const activeAt = (time: number): boolean =>
    processor.timeMap.filter((segment: any) => segment.output <= time).pop()
      .active;

  return { scope, call, process, activeAt };
}

describe('web stretcher worklet stop()', () => {
  it('cancels a start that is still in the future', async () => {
    const { call, activeAt } = await createProcessor();
    call('start', 2);
    call('stop');

    expect(activeAt(2)).toBe(false);
    expect(activeAt(3)).toBe(false);
  });

  it('never plays when the stop time precedes the start time', async () => {
    const { call, activeAt } = await createProcessor();
    call('start', 2);
    call('stop', 1);

    expect(activeAt(2)).toBe(false);
  });

  it('drops automation scheduled after the stop time', async () => {
    const { call, activeAt } = await createProcessor();
    call('start', 2);
    call('schedule', { output: 3, rate: 2 });
    call('stop', 1);

    expect(activeAt(3)).toBe(false);
  });

  it('stops immediately when the stop time is in the past', async () => {
    const { scope, call, activeAt } = await createProcessor();
    call('start', 0);
    scope.currentTime = 1;
    call('schedule', { rate: 2 });
    scope.currentTime = 5;
    call('stop', 0.5);

    expect(activeAt(5)).toBe(false);
  });

  it('keeps playing until a stop time after the start time', async () => {
    const { call, activeAt } = await createProcessor();
    call('start', 2);
    call('stop', 4);

    expect(activeAt(2)).toBe(true);
    expect(activeAt(4)).toBe(false);
  });

  it('keeps the duration passed to start()', async () => {
    const { call, activeAt } = await createProcessor();
    call('start', 2, 0, 1);

    expect(activeAt(2)).toBe(true);
    expect(activeAt(3)).toBe(false);
  });

  it('stops even after process() promotes a segment within outputLatency', async () => {
    // 60 ms output latency
    const { call, process, activeAt } = await createProcessor(
      Math.round(0.06 * SAMPLE_RATE)
    );
    call('start', 0.05);
    process();
    call('stop');
    process();

    expect(activeAt(0.05)).toBe(false);
    expect(activeAt(0.1)).toBe(false);
  });

  it('treats NaN stop time as currentTime without emptying timeMap', async () => {
    const { scope, call, process, activeAt } = await createProcessor();
    scope.currentTime = 1;
    call('start', 2);
    call('stop', Number.NaN);
    process();

    expect(activeAt(1)).toBe(false);
    expect(activeAt(2)).toBe(false);
  });
});
