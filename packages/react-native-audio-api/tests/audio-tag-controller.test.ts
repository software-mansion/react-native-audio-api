/* eslint-disable */

/**
 * The native `<Audio>` controller against a fake context: loading, pending play
 * and seek, source replacement and the metadata probe.
 */

import AudioNode from '../src/core/AudioNode';
import AudioTagController from '../src/Audio/AudioTagController';
import { IndexSizeError } from '../src/errors';
import type { AudioProps } from '../src/Audio/types';

let mockFfmpegEnabled = false;
jest.mock('../src/utils/flags', () => ({
  isFfmpegEnabled: () => mockFfmpegEnabled,
}));
jest.mock('../src/module', () => ({
  audioAPIModule: () => ({ isAndroidReleaseAssetName: () => false }),
}));
const mockContexts: { close: jest.Mock }[] = [];
jest.mock('../src/core/AudioContext', () => ({
  __esModule: true,
  default: jest.fn(() => {
    const context = { close: jest.fn(() => Promise.resolve()) };
    mockContexts.push(context);
    return context;
  }),
}));
let mockProbe: { resolve: (d: number) => void; reject: (e: Error) => void };
jest.mock('../src/encoding/AudioFileUtils', () => ({
  probeDuration: () =>
    new Promise((resolve, reject) => {
      mockProbe = { resolve, reject };
    }),
}));

const eventListeners = new Map<string, (event: unknown) => void>();
let nextSubscriptionId = 1;
globalThis.__AudioEventEmitter = {
  addAudioEventListener: (_name: string, callback: (e: unknown) => void) => {
    const id = String(nextSubscriptionId++);
    eventListeners.set(id, callback);
    return id;
  },
  removeAudioEventListener: (_name: string, id: string) => {
    eventListeners.delete(id);
  },
} as any;

function createNativeNode(duration: number) {
  return {
    numberOfInputs: 1,
    numberOfOutputs: 1,
    duration,
    onended: '0',
    onpositionchanged: '0',
    onbufferingstatechanged: '0',
    connect: jest.fn(),
    disconnect: jest.fn(),
    start: jest.fn(),
    pause: jest.fn(),
    seekToTime: jest.fn(),
  } as any;
}

/** Durations of the nodes the context creates, by source path. */
function createContext(durations: Record<string, number>) {
  const nodes: any[] = [];
  const context: any = {
    currentTime: 0,
    sampleRate: 48000,
    markRunningOnSourceStart: jest.fn(),
    context: {
      createStreamSource: jest.fn(({ source }: { source: string }) => {
        const node = createNativeNode(durations[source]);
        nodes.push(node);
        return node;
      }),
    },
  };
  context.destination = new AudioNode(context, createNativeNode(0));
  return { context, nodes };
}

function createEvents() {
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

function options(overrides: Partial<AudioProps>): AudioProps {
  return { source: 'a.mp3', preload: 'none', ...overrides };
}

const flush = () => new Promise((resolve) => setTimeout(resolve, 0));

describe('native AudioTagController', () => {
  beforeEach(() => {
    mockFfmpegEnabled = false;
  });

  it('bounds a seek made before loading by the duration of the source it plays', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10, 'b.mp3': 100 });
    const controller = new AudioTagController(options({}));

    controller.update(options({ context, source: 'a.mp3', preload: 'auto' }));
    controller.preload();
    await flush();
    expect(controller.getState().duration).toBe(10);

    controller.update(options({ context, source: 'b.mp3' }));
    controller.seekToTime(30);
    await controller.play();

    expect(nodes[1].seekToTime).toHaveBeenCalledWith(30);
    expect(nodes[1].start).toHaveBeenCalled();
  });

  it('does not start a pending play() after pause()', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10 });
    const events = createEvents();
    const controller = new AudioTagController(options(events));
    controller.update(options({ ...events, context }));

    const playing = controller.play();
    controller.pause();
    await expect(playing).rejects.toMatchObject({ name: 'AbortError' });
    await flush();

    expect(nodes[0].start).not.toHaveBeenCalled();
    expect(events.onPlay).not.toHaveBeenCalled();
    expect(events.onPause).not.toHaveBeenCalled();
    expect(controller.getState().playbackState).toBe('idle');
  });

  it('ignores a metadata probe that fails after preloading was turned off', async () => {
    mockFfmpegEnabled = true;
    const { context } = createContext({});
    const events = createEvents();
    const controller = new AudioTagController(options(events));
    const source = 'https://example.com/a.mp3';

    controller.update(
      options({ ...events, context, source, preload: 'metadata' })
    );
    controller.preload();
    expect(controller.getState().ready).toBe(false);

    controller.update(options({ ...events, context, source, preload: 'none' }));
    mockProbe.reject(new Error('probe failed'));
    await flush();

    expect(events.onError).not.toHaveBeenCalled();
    expect(controller.getState().ready).toBe(true);
  });

  it('stays playable when the metadata probe fails', async () => {
    mockFfmpegEnabled = true;
    const { context } = createContext({});
    const events = createEvents();
    const controller = new AudioTagController(options(events));

    controller.update(
      options({
        ...events,
        context,
        source: 'https://example.com/a.mp3',
        preload: 'metadata',
      })
    );
    controller.preload();
    mockProbe.reject(new Error('no duration'));
    await flush();

    expect(events.onError).not.toHaveBeenCalled();
    expect(controller.getState().ready).toBe(true);
  });

  it('rejects a pending play() when the source changes', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10, 'b.mp3': 20 });
    const controller = new AudioTagController(options({}));
    controller.update(options({ context }));

    const playing = controller.play();
    controller.update(options({ context, source: 'b.mp3' }));

    await expect(playing).rejects.toMatchObject({ name: 'AbortError' });
    expect(nodes.every((node) => !node.start.mock.calls.length)).toBe(true);
  });

  it('starts once for several play() calls waiting for the same load', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10 });
    const events = createEvents();
    const controller = new AudioTagController(options(events));
    controller.update(options({ ...events, context }));

    await Promise.all([controller.play(), controller.play()]);
    await flush();

    expect(nodes[0].start).toHaveBeenCalledTimes(1);
    expect(events.onPlay).toHaveBeenCalledTimes(1);
  });

  it('joins the load being started when onLoadStart calls play()', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10 });
    const events = createEvents();
    const controller = new AudioTagController(options(events));
    controller.update(options({ ...events, context, preload: 'auto' }));
    let playing: Promise<void> | undefined;
    events.onLoadStart.mockImplementation(() => {
      playing = controller.play();
    });

    controller.preload();

    await expect(playing).resolves.toBeUndefined();
    expect(events.onLoadStart).toHaveBeenCalledTimes(1);
    expect(nodes).toHaveLength(1);
    expect(nodes[0].start).toHaveBeenCalledTimes(1);
  });

  it('does not reject play() when the load of a replaced source ends', async () => {
    mockFfmpegEnabled = true;
    // HLS urls load asynchronously without a request.
    const first = 'https://example.com/a.m3u8';
    const second = 'https://example.com/b.m3u8';
    const { context } = createContext({ [first]: 10, [second]: 20 });
    const controller = new AudioTagController(options({}));
    controller.update(options({ context, source: first }));

    const replaced = controller.play();
    controller.update(options({ context, source: second }));
    const playing = controller.play();

    await expect(replaced).rejects.toMatchObject({ name: 'AbortError' });
    await expect(playing).resolves.toBeUndefined();
    expect(controller.getState().playbackState).toBe('playing');
  });

  it('starts a play() made before the first update', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10 });
    const controller = new AudioTagController(options({ context }));

    // A child's layout effect runs before the one that updates the controller.
    const playing = controller.play();
    controller.update(options({ context }));
    controller.preload();

    await expect(playing).resolves.toBeUndefined();
    expect(nodes[0].start).toHaveBeenCalledTimes(1);
  });

  it('loads in preload(), not in update(), and only once', () => {
    const { context } = createContext({ 'a.mp3': 10 });
    const events = createEvents();
    const controller = new AudioTagController(options(events));

    controller.update(options({ ...events, context, preload: 'auto' }));
    expect(events.onLoadStart).not.toHaveBeenCalled();
    expect(events.onLoad).not.toHaveBeenCalled();

    controller.preload();
    controller.preload();
    expect(events.onLoad).toHaveBeenCalledTimes(1);
  });

  it('keeps a playback rate set before the first update', async () => {
    const { context } = createContext({ 'a.mp3': 10 });
    const controller = new AudioTagController(options({}));

    controller.setPlaybackRate(2);
    controller.update(options({ context }));
    await controller.play();

    expect(context.context.createStreamSource).toHaveBeenCalledWith(
      expect.objectContaining({ playbackRate: 2 })
    );
  });

  it('rejects play() when starting the source throws', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10 });
    const events = createEvents();
    const controller = new AudioTagController(options(events));
    controller.update(options({ ...events, context }));
    const error = new Error('cannot start');
    context.markRunningOnSourceStart.mockImplementation(() => {
      throw error;
    });

    // The first call waits for the load, the second finds the source loaded.
    await expect(controller.play()).rejects.toBe(error);
    expect(nodes).toHaveLength(1);
    await expect(controller.play()).rejects.toBe(error);
    expect(events.onPlay).not.toHaveBeenCalled();
  });

  it('reports a failed autoPlay to onError', async () => {
    const { context } = createContext({ 'a.mp3': 10 });
    const events = createEvents();
    const error = new Error('cannot start');
    context.markRunningOnSourceStart.mockImplementation(() => {
      throw error;
    });
    const controller = new AudioTagController(options(events));

    controller.update(
      options({ ...events, context, preload: 'auto', autoPlay: true })
    );
    controller.preload();
    await flush();

    expect(events.onError).toHaveBeenCalledWith(error);
  });

  it('corrects the position of a seek past the end once the source loads', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10 });
    const events = createEvents();
    const controller = new AudioTagController(options(events));
    controller.update(options({ ...events, context, preload: 'auto' }));

    controller.seekToTime(30);
    controller.preload();

    expect(nodes[0].seekToTime).toHaveBeenCalledWith(10);
    expect(controller.getProgress().currentTime).toBe(10);
    expect(events.onPositionChange).toHaveBeenLastCalledWith(10);
  });

  it('rejects a seek to a non-finite time, as the web element does', () => {
    const controller = new AudioTagController(options({}));

    expect(() => controller.seekToTime(NaN)).toThrow(TypeError);
    expect(() => controller.seekToTime(Infinity)).toThrow(TypeError);
    expect(controller.getProgress().currentTime).toBe(0);
  });

  it('replays from onEnded with the replacement node', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10 });
    const events = createEvents();
    const controller = new AudioTagController(options(events));
    controller.update(options({ ...events, context }));
    await controller.play();
    events.onEnded.mockImplementation(() => {
      controller.seekToTime(5);
      controller.play();
    });

    eventListeners.get(nodes[0].onended)!({});

    expect(nodes[0].start).toHaveBeenCalledTimes(1);
    expect(nodes[1].seekToTime).toHaveBeenCalledWith(5);
    expect(nodes[1].start).toHaveBeenCalledTimes(1);
  });

  it('rejects a pending play() with the load error', async () => {
    const { context } = createContext({ 'a.mp3': 10 });
    context.context.createStreamSource.mockReturnValue(null);
    const events = createEvents();
    const controller = new AudioTagController(options(events));
    controller.update(options({ ...events, context }));

    await expect(controller.play()).rejects.toMatchObject({
      name: 'NotSupportedError',
    });
    expect(events.onError).toHaveBeenCalledTimes(1);
  });

  it('aborts the download of a source that was replaced', async () => {
    const signals: AbortSignal[] = [];
    const fetchMock = jest.fn(
      (_url: string, init: RequestInit) =>
        new Promise((_resolve, reject) => {
          signals.push(init.signal!);
          init.signal!.addEventListener('abort', () =>
            reject(new DOMException('Aborted', 'AbortError'))
          );
        })
    );
    const originalFetch = globalThis.fetch;
    globalThis.fetch = fetchMock as any;
    try {
      const { context } = createContext({});
      const events = createEvents();
      const controller = new AudioTagController(options(events));
      const remote = 'https://example.com/a.mp3';

      controller.update(
        options({ ...events, context, source: remote, preload: 'auto' })
      );
      controller.preload();
      expect(fetchMock).toHaveBeenCalledTimes(1);

      controller.update(options({ ...events, context, source: 'b.mp3' }));
      await flush();

      expect(signals[0].aborted).toBe(true);
      expect(events.onError).not.toHaveBeenCalled();
    } finally {
      globalThis.fetch = originalFetch;
    }
  });

  it('closes the shared context when its last tag unmounts', () => {
    const first = new AudioTagController(options({}));
    const second = new AudioTagController(options({}));
    first.update(options({}));
    second.update(options({}));
    expect(mockContexts).toHaveLength(1);

    first.unmount();
    expect(mockContexts[0].close).not.toHaveBeenCalled();
    second.unmount();
    expect(mockContexts[0].close).toHaveBeenCalledTimes(1);

    // A Strict Mode remount: the same controller is updated again.
    second.update(options({}));
    expect(mockContexts).toHaveLength(2);
  });

  it('replaces the node after ended, so the tag plays again', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10 });
    const events = createEvents();
    const controller = new AudioTagController(options(events));
    controller.update(options({ ...events, context, preload: 'auto' }));
    controller.preload();
    await controller.play();

    const endedId = nodes[0].onended;
    eventListeners.get(endedId)!({});

    expect(events.onEnded).toHaveBeenCalledTimes(1);
    expect(events.onPause).toHaveBeenCalledTimes(1);
    expect(events.onPause.mock.invocationCallOrder[0]).toBeLessThan(
      events.onEnded.mock.invocationCallOrder[0]
    );
    expect(controller.getState().playbackState).toBe('idle');
    expect(controller.getProgress().currentTime).toBe(10);
    expect(nodes).toHaveLength(2);
  });

  it('calls the handlers of the latest update', async () => {
    const { context } = createContext({ 'a.mp3': 10 });
    const first = createEvents();
    const second = createEvents();
    const controller = new AudioTagController(options(first));
    controller.update(options({ ...first, context }));
    controller.update(options({ ...second, context }));

    await controller.play();

    expect(first.onPlay).not.toHaveBeenCalled();
    expect(second.onPlay).toHaveBeenCalledTimes(1);
    // The handlers changed, the source did not: it was loaded once.
    expect(context.context.createStreamSource).toHaveBeenCalledTimes(1);
  });

  it('resets the playback rate on a new source and reports it', async () => {
    const { context } = createContext({ 'a.mp3': 10, 'b.mp3': 10 });
    const events = { ...createEvents(), onRateChange: jest.fn() };
    const controller = new AudioTagController(options(events));
    controller.update(options({ ...events, context }));

    controller.setPlaybackRate(1.5);
    controller.update(options({ ...events, context }));
    expect(controller.getState().playbackRate).toBe(1.5);

    controller.update(options({ ...events, context, source: 'b.mp3' }));

    expect(controller.getState().playbackRate).toBe(1);
    expect(events.onRateChange.mock.calls).toEqual([[1.5], [1]]);
  });

  it('rejects a volume outside 0-1, as the web element does', () => {
    const controller = new AudioTagController(options({}));

    expect(() => controller.setVolume(1.5)).toThrow(IndexSizeError);
    expect(() => controller.setVolume(-0.1)).toThrow(IndexSizeError);
    expect(() => controller.setVolume(NaN)).toThrow(TypeError);
    expect(controller.getState().volume).toBe(1);
  });

  it('reports play and pause only when playback changes', async () => {
    const { context, nodes } = createContext({ 'a.mp3': 10 });
    const events = createEvents();
    const controller = new AudioTagController(options(events));
    controller.update(options({ ...events, context }));

    controller.pause();
    expect(events.onPause).not.toHaveBeenCalled();
    expect(controller.getState().playbackState).toBe('idle');

    await controller.play();
    await controller.play();
    expect(events.onPlay).toHaveBeenCalledTimes(1);
    expect(nodes[0].start).toHaveBeenCalledTimes(1);

    controller.pause();
    controller.pause();
    expect(events.onPause).toHaveBeenCalledTimes(1);
    expect(nodes[0].pause).toHaveBeenCalledTimes(1);
    expect(controller.getState().playbackState).toBe('paused');
  });

  it('reports volume and muted together and keeps the level while muted', () => {
    const events = createEvents();
    const controller = new AudioTagController(
      options({ ...events, muted: true })
    );

    controller.setVolume(0.5);
    controller.setMuted(false);
    controller.setMuted(false);

    expect(events.onVolumeChange).toHaveBeenNthCalledWith(1, 0.5, true);
    expect(events.onVolumeChange).toHaveBeenNthCalledWith(2, 0.5, false);
    expect(events.onVolumeChange).toHaveBeenCalledTimes(2);
  });
});
