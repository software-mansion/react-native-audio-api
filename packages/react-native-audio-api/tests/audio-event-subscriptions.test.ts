/* eslint-disable */

/**
 * Event-handler attributes (`onended`, `onloopended`, `onpositionchanged`, ...)
 * must not accumulate listener registrations in the native
 * AudioEventHandlerRegistry.
 *
 * The registry is process-global and stores each handler as a
 * `std::shared_ptr<jsi::Function>`, so a registration that is never removed
 * pins the callback — and, through its closure, the node, its context and every
 * buffer they own — for the lifetime of the runtime. Nothing else can release
 * it: it is reachable from C++, so no amount of JS garbage collection helps.
 *
 * The contract these tests pin down, matching how `AudioRecorder` already
 * handles its own subscriptions:
 *
 * - Assigning a handler registers exactly one listener,
 * - Reassigning replaces it (the previous registration is removed),
 * - Assigning null removes it,
 * - Once a node's handlers are cleared, no registration is left outstanding.
 */

import AudioScheduledSourceNode from '../src/core/AudioScheduledSourceNode';
import AudioBufferBaseSourceNode from '../src/core/AudioBufferBaseSourceNode';
import AudioBufferQueueSourceNode from '../src/core/AudioBufferQueueSourceNode';

/** Records every add/remove so a test can assert nothing is left dangling. */
class RecordingEventEmitter {
  private nextId = 1;
  readonly added: { name: string; id: string }[] = [];
  readonly removed: { name: string; id: string }[] = [];

  addAudioEventListener = jest.fn(
    (name: string, _callback: unknown): string => {
      const id = `sub-${this.nextId++}`;
      this.added.push({ name, id });
      return id;
    }
  );

  removeAudioEventListener = jest.fn((name: string, id: string): void => {
    this.removed.push({ name, id });
  });

  /**
   * Subscription ids handed out but never removed — i.e. leaked into the native
   * registry.
   */
  outstanding(): string[] {
    const removedIds = new Set(this.removed.map((entry) => entry.id));
    return this.added
      .map((entry) => entry.id)
      .filter((id) => !removedIds.has(id));
  }
}

let emitter: RecordingEventEmitter;

/**
 * Minimal stand-in for the native HostObject. Only the members the TS wrappers
 * touch are present; handler-id writes are kept so tests can check what the
 * node was told.
 */
function createNativeNode(extra: Record<string, unknown> = {}) {
  return {
    numberOfInputs: 1,
    numberOfOutputs: 1,
    channelCount: 2,
    channelCountMode: 'max',
    channelInterpretation: 'speakers',
    onended: '0',
    ...extra,
  } as any;
}

function createContext() {
  return { currentTime: 0, markRunningOnSourceStart: jest.fn() } as any;
}

/**
 * Stand-in for a native AudioParam HostObject, enough for the TS AudioParam
 * wrapper.
 */
function createNativeParam(value: number) {
  return {
    value,
    defaultValue: value,
    minValue: -3.4e38,
    maxValue: 3.4e38,
    checkCurveExclusion: () => ({ status: 'ok' }),
    setValueAtTime: jest.fn(),
  };
}

beforeEach(() => {
  emitter = new RecordingEventEmitter();
  globalThis.__AudioEventEmitter = emitter as any;
});

describe('AudioScheduledSourceNode.onended', () => {
  let nativeNode: ReturnType<typeof createNativeNode>;
  let node: AudioScheduledSourceNode;

  beforeEach(() => {
    nativeNode = createNativeNode();
    node = new AudioScheduledSourceNode(createContext(), nativeNode);
  });

  it('registers a single listener and hands its id to the native node', () => {
    node.onended = () => {};

    expect(emitter.addAudioEventListener).toHaveBeenCalledTimes(1);
    expect(emitter.addAudioEventListener).toHaveBeenCalledWith(
      'ended',
      expect.any(Function)
    );
    expect(nativeNode.onended).toBe('sub-1');
  });

  it('exposes the assigned callback through the getter', () => {
    const callback = () => {};
    node.onended = callback;

    expect(node.onended).toBe(callback);
  });

  it('removes the previous registration when the handler is reassigned', () => {
    node.onended = () => {};
    node.onended = () => {};

    expect(emitter.removeAudioEventListener).toHaveBeenCalledWith(
      'ended',
      'sub-1'
    );
    expect(nativeNode.onended).toBe('sub-2');
    expect(emitter.outstanding()).toEqual(['sub-2']);
  });

  it('removes the registration when the handler is set to null', () => {
    node.onended = () => {};
    node.onended = null;

    expect(emitter.removeAudioEventListener).toHaveBeenCalledWith(
      'ended',
      'sub-1'
    );
    expect(nativeNode.onended).toBe('0');
    expect(node.onended).toBeUndefined();
    expect(emitter.outstanding()).toEqual([]);
  });

  it('does not attempt a removal when no handler was ever assigned', () => {
    node.onended = null;

    expect(emitter.removeAudioEventListener).not.toHaveBeenCalled();
    expect(nativeNode.onended).toBe('0');
  });

  it('leaves nothing registered after repeated assignment and clearing', () => {
    for (let i = 0; i < 5; i++) {
      node.onended = () => {};
    }
    node.onended = null;

    expect(emitter.outstanding()).toEqual([]);
  });
});

describe('AudioBufferBaseSourceNode.onpositionchanged', () => {
  let nativeNode: ReturnType<typeof createNativeNode>;
  let node: AudioBufferBaseSourceNode;

  beforeEach(() => {
    nativeNode = createNativeNode({
      detune: createNativeParam(0),
      playbackRate: createNativeParam(1),
      onpositionchanged: '0',
      onpositionchangedInterval: 0,
    });
    node = new AudioBufferBaseSourceNode(createContext(), nativeNode);
  });

  it('removes the previous registration when reassigned', () => {
    node.onpositionchanged = () => {};
    node.onpositionchanged = () => {};

    expect(emitter.removeAudioEventListener).toHaveBeenCalledWith(
      'positionChanged',
      'sub-1'
    );
    expect(emitter.outstanding()).toEqual(['sub-2']);
  });

  it('removes the registration when set to null', () => {
    node.onpositionchanged = () => {};
    node.onpositionchanged = null;

    expect(nativeNode.onpositionchanged).toBe('0');
    expect(emitter.outstanding()).toEqual([]);
  });
});

describe('AudioBufferQueueSourceNode.onbufferended', () => {
  let nativeNode: ReturnType<typeof createNativeNode>;
  let node: AudioBufferQueueSourceNode;

  beforeEach(() => {
    nativeNode = createNativeNode({
      detune: createNativeParam(0),
      playbackRate: createNativeParam(1),
      onbufferended: '0',
    });
    const context = createContext();
    context.context = { createBufferQueueSource: () => nativeNode };
    node = new AudioBufferQueueSourceNode(context);
  });

  it('removes the previous registration when reassigned', () => {
    node.onbufferended = () => {};
    node.onbufferended = () => {};

    expect(emitter.outstanding()).toEqual(['sub-2']);
  });

  it('removes the registration when set to null', () => {
    node.onbufferended = () => {};
    node.onbufferended = null;

    expect(nativeNode.onbufferended).toBe('0');
    expect(emitter.outstanding()).toEqual([]);
  });
});

describe('handlers on one node are independent of each other', () => {
  it('clearing onended leaves an unrelated onpositionchanged registration alone', () => {
    const nativeNode = createNativeNode({
      detune: createNativeParam(0),
      playbackRate: createNativeParam(1),
      onpositionchanged: '0',
    });
    const node = new AudioBufferBaseSourceNode(createContext(), nativeNode);

    node.onended = () => {}; // sub-1
    node.onpositionchanged = () => {}; // sub-2
    node.onended = null;

    expect(emitter.outstanding()).toEqual(['sub-2']);
    expect(nativeNode.onpositionchanged).toBe('sub-2');
  });
});
