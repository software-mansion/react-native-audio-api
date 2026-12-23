/* eslint-disable */

/**
 * What the `<Audio>` tag settles itself, so that an app only sets props, calls
 * `play`, `pause` and `seekToTime`, and draws the UI.
 *
 * The C++ node owns the track: position, end, replay, looping and failures. The
 * tests for those are in `sources/streamSource`. JS owns what the node cannot
 * see: the download, promises, props, system events and events that arrive
 * late.
 */

jest.mock('../src/core/AudioListener', () => ({
  __esModule: true,
  default: class {},
}));
jest.mock('../src/utils/flags', () => ({ isFfmpegEnabled: () => false }));
jest.mock('../src/module', () => ({
  audioAPIModule: () => ({
    isAndroidReleaseAssetName: () => false,
    native: { observeAudioInterruptions: jest.fn() },
  }),
}));

import AudioContext from '../src/core/AudioContext';
import AudioTagController from '../src/Audio/AudioTagController';
import type { AudioProps } from '../src/Audio/types';
import {
  createContext,
  createEvents,
  createNativeNode,
  eventLoop,
  flush,
  openSoon,
  options,
  reachEnd,
} from './audioTagHarness';

const SONG_A = 'https://example.com/a.mp3';
const SONG_B = 'https://example.com/b.mp3';

function createTag(
  overrides: Partial<AudioProps> = {},
  { context, nodes } = createContext()
) {
  const events = createEvents();
  const props = options({ ...events, context, ...overrides });
  const tag = new AudioTagController(props);
  tag.update(props);
  tag.preload();
  return { tag, context, nodes, events, props };
}

/** A tag playing a loaded track of 10 s. */
async function createPlayingTag(overrides: Partial<AudioProps> = {}) {
  const created = createTag({ preload: 'auto', ...overrides });
  await flush();
  await created.tag.play();
  return { ...created, node: created.nodes[0] };
}

const playbackState = (tag: AudioTagController) => tag.getState().playbackState;
const position = (tag: AudioTagController) => tag.getProgress().currentTime;

describe('commands while the source downloads', () => {
  const originalFetch = globalThis.fetch;
  /** Finishes the download of a URL. */
  let finishDownload: Record<string, () => void>;

  beforeEach(() => {
    finishDownload = {};
    globalThis.fetch = jest.fn(
      (url: string, { signal }: RequestInit) =>
        new Promise((resolve, reject) => {
          finishDownload[url] = () =>
            resolve({
              ok: true,
              arrayBuffer: () => Promise.resolve(new ArrayBuffer(8)),
            });
          signal!.addEventListener('abort', () => reject(new Error('aborted')));
        })
    ) as any;
  });

  afterEach(() => {
    globalThis.fetch = originalFetch;
  });

  // Situation: on a slow network the user taps play, then pause.
  // Current: the finished download starts playback anyway.
  // Expected: nothing plays.
  it('stays silent when pause() follows play()', async () => {
    const { tag, nodes, events } = createTag({ source: SONG_A });

    const playing = tag.play();
    tag.pause();
    await expect(playing).rejects.toMatchObject({ name: 'AbortError' });
    finishDownload[SONG_A]();
    await flush();

    expect(playbackState(tag)).toBe('idle');
    expect(nodes.every((node) => !node.start.mock.calls.length)).toBe(true);
    expect(events.onPlay).not.toHaveBeenCalled();
    expect(events.onPause).not.toHaveBeenCalled();
  });

  // Situation: the user pauses an autoplaying screen before it has loaded.
  // Current: the pause is ignored, as nothing plays yet, so it autoplays.
  // Expected: pause() turns autoplay off for that source, as on the web.
  it('does not autoplay after pause()', async () => {
    const { tag, nodes } = createTag({
      source: SONG_A,
      preload: 'auto',
      autoPlay: true,
    });

    tag.pause();
    finishDownload[SONG_A]();
    await flush();

    expect(playbackState(tag)).toBe('idle');
    expect(nodes.every((node) => !node.start.mock.calls.length)).toBe(true);
  });

  // Situation: an impatient user taps play twice.
  // Current: each call fires onPlay, so an app counts two listens.
  // Expected: one start and one onPlay.
  it('starts once for several play() calls', async () => {
    const { tag, nodes, events } = createTag({ source: SONG_A });

    const playing = Promise.all([tag.play(), tag.play()]);
    finishDownload[SONG_A]();
    await playing;
    await flush();

    expect(events.onPlay).toHaveBeenCalledTimes(1);
    expect(nodes[0].start).toHaveBeenCalledTimes(1);
  });

  // Situation: the user skips to the next song while this one still loads.
  // Current: the cancelled download rejects the new song's play() too.
  // Expected: only the play() of the skipped song is rejected.
  it('does not fail the play() of a new source when the old one is cancelled', async () => {
    const { tag, events, props } = createTag({ source: SONG_A });
    const skipped = tag.play();
    skipped.catch(() => {});

    tag.update({ ...props, source: SONG_B });
    const playing = tag.play();
    playing.catch(() => {});
    await flush();
    finishDownload[SONG_B]();

    await expect(playing).resolves.toBeUndefined();
    await expect(skipped).rejects.toMatchObject({ name: 'AbortError' });
    expect(events.onError).not.toHaveBeenCalled();
  });
});

describe('commands around the end of the track', () => {
  // Situation: the user taps a replay button.
  // Current: every end creates a new node, and commands meanwhile get lost.
  // Expected: one native node lives as long as its source.
  it('replays on the same native node', async () => {
    const { tag, context, node, events } = await createPlayingTag();

    reachEnd(node);
    eventLoop.dispatch(node.onended);

    expect(playbackState(tag)).toBe('idle');
    expect(position(tag)).toBe(10);
    expect(events.onPause).toHaveBeenCalledTimes(1);
    expect(events.onEnded).toHaveBeenCalledTimes(1);
    // As on the web, where the end fires `pause` before `ended`.
    expect(events.onPause.mock.invocationCallOrder[0]).toBeLessThan(
      events.onEnded.mock.invocationCallOrder[0]
    );

    await tag.play();

    expect(context.context.createStreamSource).toHaveBeenCalledTimes(1);
    expect(node.start).toHaveBeenCalledTimes(2);
  });

  // Situation: an app repeats a song by calling play() in onEnded.
  // Current: it starts the finished node, then swaps it: shown playing, silent.
  // Expected: the song plays again.
  it('plays again when onEnded calls play()', async () => {
    const onEnded = jest.fn(() => {
      tag.play();
    });
    const { tag, nodes } = await createPlayingTag({ onEnded });
    const [first] = nodes;

    reachEnd(first);
    eventLoop.dispatch(first.onended);
    await flush();

    // The node the tag now holds, started after the end.
    const lastStart = nodes.at(-1).start.mock.invocationCallOrder.at(-1);
    expect(playbackState(tag)).toBe('playing');
    expect(lastStart).toBeGreaterThan(onEnded.mock.invocationCallOrder[0]);
  });

  // Situation: the user drags the playhead back before JS hears of the end.
  // Current: the late `ended` discards the seek and jumps to the end.
  // Expected: playback goes on from there; to the user it never stopped.
  it('keeps playing from a seek made before `ended` was delivered', async () => {
    const { tag, nodes, node, events } = await createPlayingTag();

    reachEnd(node);
    tag.seekToTime(3);
    eventLoop.dispatch(node.onended);

    expect(position(tag)).toBe(3);
    expect(playbackState(tag)).toBe('playing');
    expect(events.onEnded).not.toHaveBeenCalled();
    // Native stopped at the end, and a seek alone does not start it again.
    expect(nodes.at(-1).start).toHaveBeenCalledTimes(2);
  });

  // Situation: the user pauses and plays just before `ended` is delivered.
  // Current: the late `ended` shows the tag as stopped while it replays.
  // Expected: the stale event is ignored.
  it('ignores an `ended` that a later play() made stale', async () => {
    const { tag, node, events } = await createPlayingTag();

    reachEnd(node);
    tag.pause();
    await tag.play();
    eventLoop.dispatch(node.onended);

    expect(playbackState(tag)).toBe('playing');
    expect(events.onPause).toHaveBeenCalledTimes(1);
  });
});

describe('seeking', () => {
  // Situation: the user scrubs while an older position waits in the queue.
  // Current: JS trusts it, so the playhead jumps back under the finger.
  // Expected: the playhead stays at the last target.
  it.each([
    ['sent before the seek', [8], 1],
    ['of an earlier seek of the same scrub', [3, 8], 3],
  ])(
    'does not move the playhead back to a position %s',
    async (_case, targets, latePosition) => {
      const { tag, node, events } = await createPlayingTag();

      targets.forEach((target) => tag.seekToTime(target));
      eventLoop.dispatch(node.onpositionchanged, { value: latePosition });

      expect(position(tag)).toBe(8);
      expect(events.onPositionChange).toHaveBeenLastCalledWith(8);
    }
  );
});

describe('sources that fail or change', () => {
  // Situation: the download worked, but the file is damaged or unsupported.
  // Current: onLoad fires, no error does, and the tag shows playing.
  // Expected: onError fires, play() rejects and the next one loads again.
  it('reports a source native could not open, and loads it again on play()', async () => {
    const unopened = createContext({}, { opens: false });
    const { tag, context, nodes, events } = createTag({}, unopened);
    const playing = tag.play();
    playing.catch(() => {});
    await flush();

    eventLoop.dispatch(nodes[0].onerror, { message: 'cannot open' });

    await expect(playing).rejects.toBeInstanceOf(Error);
    expect(events.onError).toHaveBeenCalledTimes(1);
    expect(events.onLoad).not.toHaveBeenCalled();
    expect(playbackState(tag)).toBe('idle');

    tag.play().catch(() => {});
    await flush();
    expect(context.context.createStreamSource).toHaveBeenCalledTimes(2);
  });

  // Situation: the connection drops in the middle of a song.
  // Current: JS only hears of an end, so a playlist skips the song.
  // Expected: onError fires, not onEnded, and the position is kept.
  it('reports a failure during playback as an error, not as the end', async () => {
    const { tag, node, events } = await createPlayingTag();
    node.currentTime = 4;
    eventLoop.dispatch(node.onerror, { message: 'connection lost' });

    expect(events.onError).toHaveBeenCalledTimes(1);
    expect(events.onEnded).not.toHaveBeenCalled();
    expect(playbackState(tag)).not.toBe('playing');
    expect(position(tag)).toBe(4);
  });

  // Situation: an access token expires and the app passes new headers.
  // Current: they count as a new source, so the song stops.
  // Expected: the song goes on.
  it('keeps playing when only the request headers change', async () => {
    const source = { uri: 'a.mp3', headers: { Authorization: 'old' } };
    const { tag, props, node } = await createPlayingTag({ source });

    tag.update({
      ...props,
      source: { uri: 'a.mp3', headers: { Authorization: 'new' } },
    });

    expect(playbackState(tag)).toBe('playing');
    expect(node.pause).not.toHaveBeenCalled();
  });

  // Situation: a timer calls play() after the user left the screen.
  // Current: the source loads and plays, with no controls left to stop it.
  // Expected: nothing plays.
  it('stays silent when play() is called after unmount', async () => {
    const { tag, nodes } = createTag();
    tag.unmount();

    tag.play().catch(() => {});
    await flush();

    expect(nodes.every((node) => !node.start.mock.calls.length)).toBe(true);
    expect(playbackState(tag)).toBe('idle');
  });
});

describe('releasing the native node', () => {
  // Situation: the user skips a song or leaves the screen while it plays.
  // Current: the node is only paused, so its decoder waits for garbage collection.
  // Expected: it is stopped, and that is not reported as the end of the song.
  it.each([
    [
      'another source replaces it',
      (tag: AudioTagController, props: AudioProps) =>
        tag.update({ ...props, source: 'b.mp3' }),
    ],
    ['the tag unmounts', (tag: AudioTagController) => tag.unmount()],
  ])('stops the node when %s', async (_case, release) => {
    const { tag, node, events, props } = await createPlayingTag();
    const endedListener = node.onended;

    release(tag, props);
    // Native sends `ended` for a stopped node too.
    eventLoop.dispatch(endedListener);

    expect(events.onEnded).not.toHaveBeenCalled();
    expect(node.stop).toHaveBeenCalledTimes(1);
    expect(node.stop).toHaveBeenCalledWith(0);
  });

  // Situation: a playlist preloads a song, and the user skips it before it plays.
  // Current: the node is only paused, so its decoder waits for garbage collection.
  // Expected: it is stopped like one that played.
  it('stops a preloaded node that never played', async () => {
    const { tag, nodes, props } = createTag({ preload: 'auto' });
    await flush();

    tag.update({ ...props, source: 'b.mp3' });

    expect(nodes[0].stop).toHaveBeenCalledTimes(1);
  });
});

describe('system events', () => {
  const interrupt = (type: 'began' | 'ended', shouldResume = false) =>
    eventLoop.broadcast('interruption', { type, shouldResume });

  // Situation: a phone call comes in, and ends.
  // Current: the tag shows playing during the call.
  // Expected: paused during the call, then playing if the system allows.
  it('pauses for an interruption and resumes when the system allows it', async () => {
    const { tag, events } = await createPlayingTag();

    interrupt('began');
    expect(playbackState(tag)).toBe('paused');
    expect(events.onPause).toHaveBeenCalledTimes(1);

    interrupt('ended', true);
    expect(playbackState(tag)).toBe('playing');
  });

  // Situation: the user starts a podcast in another app.
  // Current: the tag still shows playing.
  // Expected: it is paused, and stays so.
  it('stays paused when the system does not allow resuming', async () => {
    const { tag } = await createPlayingTag();

    interrupt('began');
    interrupt('ended', false);

    expect(playbackState(tag)).toBe('paused');
  });

  // Situation: the user pauses the song before or during a phone call.
  // Expected: nothing plays by itself after the call.
  it.each(['before', 'during'])(
    'does not resume what the user paused %s the interruption',
    async (when) => {
      const { tag, node } = await createPlayingTag();

      if (when === 'before') {
        tag.pause();
      }
      interrupt('began');
      if (when === 'during') {
        tag.pause();
      }
      interrupt('ended', true);

      expect(playbackState(tag)).toBe('paused');
      expect(node.start).toHaveBeenCalledTimes(1);
    }
  );

  // Situation: the headphones are pulled out on a bus.
  // Current: the song goes on through the speaker.
  // Expected: it pauses, as both platforms ask of players.
  it('pauses when headphones are unplugged', async () => {
    const { tag, node } = await createPlayingTag();

    eventLoop.broadcast('routeChange', { reason: 'OldDeviceUnavailable' });

    expect(playbackState(tag)).toBe('paused');
    expect(node.pause).toHaveBeenCalledTimes(1);
  });
});

describe('the engine behind the context', () => {
  const createAudioContext = globalThis.__createAudioContext;
  let native: any;

  beforeEach(() => {
    native = {
      sampleRate: 48000,
      currentTime: 0,
      state: 'suspended',
      destination: createNativeNode(0),
      listener: {},
      createStreamSource: () => openSoon(createNativeNode(10)),
      resume: jest.fn(async () => {
        native.state = 'running';
      }),
    };
    globalThis.__createAudioContext = () => native;
  });

  afterEach(() => {
    globalThis.__createAudioContext = createAudioContext;
  });

  // Situation: a call ended without resuming, or the output device failed.
  // Current: JS believes the engine runs, so play() never restarts it.
  // Expected: play() brings the sound back.
  it('restarts on play() after the system stopped it', async () => {
    const context = new AudioContext({ sampleRate: 48000 });
    const { tag } = await createPlayingTag({ context });
    await flush();
    expect(context.state).toBe('running');

    native.state = 'suspended';
    tag.pause();
    await tag.play();
    await flush();

    expect(context.state).toBe('running');
  });

  // Situation: the user taps play during a call and the system refuses.
  // Current: the error is swallowed and the tag shows playing.
  // Expected: play() rejects, as on the web, so the app can show it.
  it('rejects play() when it cannot start', async () => {
    native.resume.mockRejectedValue(new Error('session is busy'));
    const context = new AudioContext({ sampleRate: 48000 });
    const { tag } = createTag({ context, preload: 'auto' });

    await expect(tag.play()).rejects.toBeInstanceOf(Error);

    expect(playbackState(tag)).not.toBe('playing');
  });
});
