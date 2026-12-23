/* eslint-disable */

/**
 * A context's `stateChange` registration must not outlive the context.
 *
 * Every context registers one `stateChange` listener in the process-global
 * native EventLoop, which keeps the callback as a
 * `std::shared_ptr<jsi::Function>`. The callback closes over the context, so a
 * registration that is never removed retains the JS context and the native
 * context behind it (graph, disposer and offloader threads, buffers) for the
 * lifetime of the runtime.
 *
 * Natively the `closed` statechange is dispatched after the close/render
 * promise resolves, so the registration has to survive until that event is
 * delivered and be released by it.
 */

jest.mock('react-native', () => ({
  TurboModuleRegistry: {
    get: jest.fn(() => ({
      getDevicePreferredSampleRate: jest.fn(() => 44100),
    })),
  },
}));

import AudioContext from '../src/core/AudioContext';
import OfflineAudioContext from '../src/core/OfflineAudioContext';
import { InvalidStateError } from '../src/errors';

type Listener = (event: unknown) => void;

class RecordingEventEmitter {
  private nextId = 1;
  readonly listeners = new Map<string, { name: string; callback: Listener }>();

  addAudioEventListener = jest.fn(
    (name: string, callback: Listener): string => {
      const id = `sub-${this.nextId++}`;
      this.listeners.set(id, { name, callback });
      return id;
    }
  );

  removeAudioEventListener = jest.fn((_name: string, id: string): void => {
    this.listeners.delete(id);
  });

  outstanding(name: string): string[] {
    return [...this.listeners.entries()]
      .filter(([, entry]) => entry.name === name)
      .map(([id]) => id);
  }

  /**
   * Mirrors the native event loop: delivers to the listener id the context was
   * given.
   */
  dispatch(id: string, event: unknown): void {
    this.listeners.get(id)?.callback(event);
  }
}

const LISTENER_PARAMS = [
  'positionX',
  'positionY',
  'positionZ',
  'forwardX',
  'forwardY',
  'forwardZ',
  'upX',
  'upY',
  'upZ',
];

function createNativeParam() {
  return {
    value: 0,
    defaultValue: 0,
    minValue: -3.4e38,
    maxValue: 3.4e38,
    checkCurveExclusion: () => ({ status: 'ok' }),
    setValueAtTime: jest.fn(),
  };
}

function createNativeContext(extra: Record<string, unknown> = {}) {
  return {
    sampleRate: 44100,
    currentTime: 0,
    state: 'suspended',
    onstatechange: '0',
    onerror: '0',
    destination: { numberOfInputs: 1, numberOfOutputs: 0 },
    listener: Object.fromEntries(
      LISTENER_PARAMS.map((name) => [name, createNativeParam()])
    ),
    close: jest.fn(() => Promise.resolve(undefined)),
    ...extra,
  } as any;
}

let emitter: RecordingEventEmitter;
let nativeContext: ReturnType<typeof createNativeContext>;
const createAudioContext = globalThis.__createAudioContext;
const createOfflineAudioContext = globalThis.__createOfflineAudioContext;

beforeEach(() => {
  emitter = new RecordingEventEmitter();
  globalThis.__AudioEventEmitter = emitter as any;
  nativeContext = createNativeContext();
  globalThis.__createAudioContext = jest.fn(() => nativeContext);
});

afterEach(() => {
  globalThis.__createAudioContext = createAudioContext;
  globalThis.__createOfflineAudioContext = createOfflineAudioContext;
});

describe('AudioContext stateChange subscription', () => {
  it('registers a single listener and hands its id to the native context', () => {
    new AudioContext({ sampleRate: 44100 });

    expect(emitter.outstanding('stateChange')).toEqual(['sub-1']);
    expect(nativeContext.onstatechange).toBe('sub-1');
  });

  it('keeps the listener across non-terminal state changes', () => {
    const context = new AudioContext({ sampleRate: 44100 });
    const onstatechange = jest.fn();
    context.onstatechange = onstatechange;

    emitter.dispatch('sub-1', { state: 'running' });
    emitter.dispatch('sub-1', { state: 'suspended' });

    expect(onstatechange).toHaveBeenCalledTimes(2);
    expect(emitter.outstanding('stateChange')).toEqual(['sub-1']);
  });

  it('delivers the closed statechange that arrives after close() resolves, then releases the listener', async () => {
    const context = new AudioContext({ sampleRate: 44100 });
    const onstatechange = jest.fn();
    context.onstatechange = onstatechange;

    await context.close();
    expect(emitter.outstanding('stateChange')).toEqual(['sub-1']);

    emitter.dispatch('sub-1', { state: 'closed' });

    expect(onstatechange).toHaveBeenCalledTimes(1);
    expect(emitter.removeAudioEventListener).toHaveBeenCalledWith(
      'stateChange',
      'sub-1'
    );
    expect(emitter.outstanding('stateChange')).toEqual([]);
    expect(nativeContext.onstatechange).toBe('0');
  });

  it('releases the listener even when the onstatechange handler throws', async () => {
    const context = new AudioContext({ sampleRate: 44100 });
    context.onstatechange = () => {
      throw new Error('handler failure');
    };

    await context.close();

    expect(() => emitter.dispatch('sub-1', { state: 'closed' })).toThrow(
      'handler failure'
    );
    expect(emitter.outstanding('stateChange')).toEqual([]);
  });

  it('leaves nothing registered after many contexts are created and closed', async () => {
    for (let i = 0; i < 5; i++) {
      nativeContext = createNativeContext();
      const context = new AudioContext({ sampleRate: 44100 });
      await context.close();
      emitter.dispatch(nativeContext.onstatechange, { state: 'closed' });
    }

    expect(emitter.outstanding('stateChange')).toEqual([]);
    expect(emitter.outstanding('contextError')).toEqual([]);
  });
});

describe('AudioContext state', () => {
  it('changes together with the promise, not with the engine', async () => {
    let resolveResume = (_: undefined) => {};
    nativeContext = createNativeContext({
      resume: () => new Promise((resolve) => (resolveResume = resolve)),
    });
    const context = new AudioContext({ sampleRate: 44100 });

    const resuming = context.resume();
    nativeContext.state = 'running';
    expect(context.state).toBe('suspended');

    resolveResume(undefined);
    await resuming;
    expect(context.state).toBe('running');
  });

  it('changes after onerror and before onstatechange when the stream fails', async () => {
    nativeContext = createNativeContext({ resume: () => Promise.resolve() });
    const context = new AudioContext({ sampleRate: 44100 });
    await context.resume();
    const seen: string[] = [];
    context.onerror = () => {
      seen.push(`error: ${context.state}`);
      throw new Error('handler failure');
    };
    context.onstatechange = () => seen.push(`statechange: ${context.state}`);

    nativeContext.state = 'suspended';
    expect(() => emitter.dispatch(nativeContext.onerror, {})).toThrow(
      'handler failure'
    );
    emitter.dispatch(nativeContext.onstatechange, { state: 'suspended' });

    expect(seen).toEqual(['error: running', 'statechange: suspended']);
  });

  it('is suspended between a failure and the restart that followed it', async () => {
    nativeContext = createNativeContext({ resume: () => Promise.resolve() });
    const context = new AudioContext({ sampleRate: 44100 });
    await context.resume();
    // The engine has already restarted, but JS has yet to learn about both.
    nativeContext.state = 'running';
    const restarting = context.resume();

    emitter.dispatch(nativeContext.onerror, {});
    expect(context.state).toBe('suspended');

    await restarting;
    expect(context.state).toBe('running');
  });

  it('is suspended after a failed restart', async () => {
    const resume = jest.fn(() => Promise.resolve());
    nativeContext = createNativeContext({ resume });
    const context = new AudioContext({ sampleRate: 44100 });
    await context.resume();

    resume.mockReturnValueOnce(Promise.reject(new Error('no device')));

    await expect(context.resume()).rejects.toMatchObject({
      name: 'InvalidStateError',
      message: 'no device',
    });
    expect(context.state).toBe('suspended');
  });

  it('publishes closed only when a close() queued behind it settles', async () => {
    let settleClose = () => {};
    nativeContext = createNativeContext({
      resume: () => Promise.reject(new Error('closed')),
      close: () =>
        new Promise<undefined>((resolve) => {
          settleClose = () => resolve(undefined);
        }),
    });
    const context = new AudioContext({ sampleRate: 44100 });
    const resuming = context.resume();
    const closing = context.close();
    nativeContext.state = 'closed';

    await expect(resuming).rejects.toThrow(InvalidStateError);
    expect(context.state).toBe('suspended');

    settleClose();
    await closing;
    expect(context.state).toBe('closed');
  });
});

describe('a source start', () => {
  it('resumes the context only when the engine is suspended', async () => {
    const resume = jest.fn(() => Promise.resolve());
    nativeContext = createNativeContext({ resume, state: 'running' });
    const context = new AudioContext({ sampleRate: 44100 });
    await context.resume();
    context.markRunningOnSourceStart();
    expect(resume).toHaveBeenCalledTimes(1);

    // `state` still reads 'running' in here.
    context.onerror = () => context.markRunningOnSourceStart();
    nativeContext.state = 'suspended';
    emitter.dispatch(nativeContext.onerror, {});

    expect(resume).toHaveBeenCalledTimes(2);
  });

  it('leaves a context the app suspended alone until resume()', async () => {
    const resume = jest.fn(() => Promise.resolve());
    const suspend = jest.fn(() => Promise.resolve());
    nativeContext = createNativeContext({ resume, suspend });
    const context = new AudioContext({ sampleRate: 44100 });

    await context.suspend();
    context.markRunningOnSourceStart();
    expect(resume).not.toHaveBeenCalled();

    await context.resume();
    context.markRunningOnSourceStart();
    expect(resume).toHaveBeenCalledTimes(2);
  });

  it('keeps a suspend() pending during an error', async () => {
    const resume = jest.fn(() => Promise.resolve());
    const suspend = jest.fn(() => Promise.resolve());
    nativeContext = createNativeContext({ resume, suspend });
    const context = new AudioContext({ sampleRate: 44100 });
    await context.resume();

    const suspending = context.suspend();
    nativeContext.state = 'suspended';
    emitter.dispatch(nativeContext.onerror, {});
    await suspending;
    context.markRunningOnSourceStart();

    expect(resume).toHaveBeenCalledTimes(1);
  });

  it('keeps a suspend() called from onerror', async () => {
    const resume = jest.fn(() => Promise.resolve());
    const suspend = jest.fn(() => Promise.resolve());
    nativeContext = createNativeContext({ resume, suspend });
    const context = new AudioContext({ sampleRate: 44100 });
    await context.resume();

    let suspending: Promise<undefined> | undefined;
    context.onerror = () => {
      suspending = context.suspend();
    };
    nativeContext.state = 'suspended';
    emitter.dispatch(nativeContext.onerror, {});
    await suspending;
    context.markRunningOnSourceStart();

    expect(resume).toHaveBeenCalledTimes(1);
  });

  it('leaves a context the app suspended alone after an error', async () => {
    const resume = jest.fn(() => Promise.resolve());
    const suspend = jest.fn(() => Promise.resolve());
    nativeContext = createNativeContext({ resume, suspend });
    const context = new AudioContext({ sampleRate: 44100 });
    const onerror = jest.fn();
    context.onerror = onerror;
    await context.suspend();

    emitter.dispatch(nativeContext.onerror, {});
    context.markRunningOnSourceStart();

    expect(onerror).toHaveBeenCalledTimes(1);
    expect(context.state).toBe('suspended');
    expect(resume).not.toHaveBeenCalled();
  });
});

describe('OfflineAudioContext stateChange subscription', () => {
  it('releases the listener once rendering finishes and closed is delivered', async () => {
    const renderedBuffer = {
      length: 1,
      duration: 1 / 44100,
      sampleRate: 44100,
      numberOfChannels: 1,
      getChannelData: jest.fn(),
    };
    nativeContext = createNativeContext({
      startRendering: jest.fn(() => Promise.resolve(renderedBuffer)),
    });
    globalThis.__createOfflineAudioContext = jest.fn(() => nativeContext);

    const context = new OfflineAudioContext(1, 1, 44100);
    const onstatechange = jest.fn();
    context.onstatechange = onstatechange;

    const rendering = context.startRendering();
    expect(context.state).toBe('running');
    await rendering;
    expect(context.state).toBe('closed');
    emitter.dispatch('sub-1', { state: 'running' });
    expect(emitter.outstanding('stateChange')).toEqual(['sub-1']);

    emitter.dispatch('sub-1', { state: 'closed' });

    expect(onstatechange).toHaveBeenCalledTimes(2);
    expect(emitter.outstanding('stateChange')).toEqual([]);
    expect(nativeContext.onstatechange).toBe('0');
  });
});

describe('OfflineAudioContext lifecycle calls', () => {
  function createOfflineContext(
    native: Record<string, unknown>
  ): OfflineAudioContext {
    nativeContext = createNativeContext(native);
    globalThis.__createOfflineAudioContext = jest.fn(() => nativeContext);
    return new OfflineAudioContext(1, 44100, 44100);
  }

  it('reports every native rejection as an InvalidStateError', async () => {
    const reject = () => Promise.reject(new Error('rejected'));
    const context = createOfflineContext({
      resume: reject,
      suspend: reject,
    });

    await expect(context.resume()).rejects.toThrow(InvalidStateError);
    await expect(context.suspend(0.5)).rejects.toThrow(InvalidStateError);
  });

  it('keeps running when an earlier suspend is rejected', async () => {
    const context = createOfflineContext({
      suspend: () => Promise.reject(new Error('out of range')),
      startRendering: () => new Promise(() => {}),
    });

    const suspending = context.suspend(-1);
    context.startRendering();

    await expect(suspending).rejects.toThrow(InvalidStateError);
    expect(context.state).toBe('running');
  });

  it('resumes a context that is already running', async () => {
    const context = createOfflineContext({
      startRendering: () => new Promise(() => {}),
      resume: () => Promise.resolve(undefined),
    });
    context.startRendering();

    await expect(context.resume()).resolves.toBeUndefined();

    expect(context.state).toBe('running');
  });
});
