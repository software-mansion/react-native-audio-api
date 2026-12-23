/* eslint-disable */

import AudioNode from '../src/core/AudioNode';
import type { AudioProps } from '../src/Audio/types';

/**
 * The native event loop: events reach JS one by one, some time after native
 * sent them. Tests deliver them by hand, which is what lets a command come in
 * between.
 */
class FakeEventLoop {
  private nextId = 1;
  private readonly listeners = new Map<
    string,
    { name: string; callback: (event: unknown) => void }
  >();

  addAudioEventListener = (name: string, callback: (e: unknown) => void) => {
    const id = String(this.nextId++);
    this.listeners.set(id, { name, callback });
    return id;
  };

  removeAudioEventListener = (_name: string, id: string) => {
    this.listeners.delete(id);
  };

  /** Delivers an event to the listener a native object was handed. */
  dispatch(id: string | undefined, event: unknown = {}): void {
    if (id === undefined || id === '0') {
      throw new Error('The tag does not listen for this event.');
    }
    this.listeners.get(id)?.callback(event);
  }

  /** Delivers a system event, which goes to every listener of that name. */
  broadcast(name: string, event: unknown): void {
    [...this.listeners.values()]
      .filter((listener) => listener.name === name)
      .forEach((listener) => listener.callback(event));
  }
}

export const eventLoop = new FakeEventLoop();
// Into the object already there: `systemEvents` keeps the one it finds on import.
Object.assign(globalThis.__AudioEventEmitter, {
  addAudioEventListener: eventLoop.addAudioEventListener,
  removeAudioEventListener: eventLoop.removeAudioEventListener,
});

/**
 * A `StreamSourceNode` HostObject. Position and end behave as the C++ tests in
 * `sources/streamSource` specify, so keep the two in step: a seek is the
 * position at once, and starting or seeking a finished source makes it
 * unfinished.
 */
export function createNativeNode(duration: number) {
  const node = {
    numberOfInputs: 1,
    numberOfOutputs: 1,
    duration,
    currentTime: 0,
    hasEnded: false,
    // Sent once the source is open, or once it failed to open or to be read.
    onloaded: '0',
    onerror: '0',
    onended: '0',
    onpositionchanged: '0',
    onbufferingstatechanged: '0',
    connect: jest.fn(),
    disconnect: jest.fn(),
    start: jest.fn(() => {
      if (node.hasEnded) {
        node.currentTime = 0;
        node.hasEnded = false;
      }
    }),
    pause: jest.fn(),
    // Final, unlike the end. The native method requires the time.
    stop: jest.fn(),
    seekToTime: jest.fn((seconds: number) => {
      node.currentTime = seconds;
      node.hasEnded = false;
    }),
  } as any;
  return node;
}

/** Reports the source as open shortly after the node is created, as native does. */
export function openSoon(node: any) {
  Promise.resolve().then(() => {
    if (node.onloaded !== '0') {
      eventLoop.dispatch(node.onloaded);
    }
  });
  return node;
}

/** Plays a node to its end. JS hears of it once `onended` is dispatched. */
export function reachEnd(node: any): void {
  node.currentTime = node.duration;
  node.hasEnded = true;
}

/**
 * @param durations - Duration of each source by path, 10 s when left out.
 * @param opens - Whether sources open. When false, a test reports the outcome.
 */
export function createContext(
  durations: Record<string, number> = {},
  { opens = true } = {}
) {
  const nodes: any[] = [];
  const context: any = {
    currentTime: 0,
    sampleRate: 48000,
    markRunningOnSourceStart: jest.fn(),
    context: {
      createStreamSource: jest.fn(({ source }: { source: string }) => {
        const node = createNativeNode(durations[source] ?? 10);
        nodes.push(node);
        return opens ? openSoon(node) : node;
      }),
    },
  };
  context.destination = new AudioNode(context, createNativeNode(0));
  return { context, nodes };
}

export function createEvents() {
  return {
    onLoadStart: jest.fn(),
    onLoad: jest.fn(),
    onError: jest.fn(),
    onPositionChange: jest.fn(),
    onEnded: jest.fn(),
    onPlay: jest.fn(),
    onPause: jest.fn(),
    onVolumeChange: jest.fn(),
    onWaiting: jest.fn(),
    onPlaying: jest.fn(),
  };
}

export function options(overrides: Partial<AudioProps>): AudioProps {
  return { source: 'a.mp3', preload: 'none', ...overrides };
}

/** Lets every promise that can settle do so. */
export const flush = () => new Promise((resolve) => setTimeout(resolve, 0));
