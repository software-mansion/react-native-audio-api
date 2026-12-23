import type AudioContext from '../core/AudioContext';
import type AudioNode from '../core/AudioNode';
import type { InternalAudioTagHandle } from '../core/AudioTagHandle';
import type BaseAudioContext from '../core/BaseAudioContext';
import { probeDuration } from '../encoding/AudioFileUtils';
import { AbortError, NotSupportedError } from '../errors';
import { audioAPIModule } from '../module';
import { isFfmpegEnabled } from '../utils/flags';
import { base64ToArrayBuffer } from '../utils';
import {
  isRemoteHttpUrl,
  loadRemoteHttpSource,
} from '../utils/remoteHttpSource';
import AudioTagControllerBase from './AudioTagControllerBase';
import type { Playback } from './AudioTagControllerBase';
import { StreamSourceNode, assertValidPlaybackRate } from './StreamSourceNode';
import type { AudioProps, PreloadType } from './types';
import {
  acquireSharedContext,
  assertValidVolume,
  clampToTrack,
  getSourceHeaders,
  releaseSharedContext,
  resolveSourcePath,
} from './utils';

function preloadMode(props: AudioProps): PreloadType {
  return props.preload || 'auto';
}

/**
 * Native `<Audio>`: loads the source, plays it through a `StreamSourceNode` and
 * replaces that node after `ended`, so the tag can play again.
 */
export default class AudioTagController extends AudioTagControllerBase {
  /**
   * What `update` last applied, `null` before the first one and after
   * `unmount`. A string, so that an inline `source={{ uri, headers }}` is not
   * taken for a new source on every render of the parent.
   */
  private sourceKey: string | null = null;
  /** Set by `update`, so that a failed preload is not retried on each render. */
  private isPreloadDue = false;
  private path = '';
  private headers: Record<string, string> | undefined;
  /** Set by the first `update`; nothing loads before it. */
  private context!: BaseAudioContext;
  /** Held while the tag is given no context of its own. */
  private sharedContext: AudioContext | null = null;

  private streamSource: StreamSourceNode | null = null;
  /** The source whose position and buffering events are subscribed to. */
  private trackedSource: StreamSourceNode | null = null;
  private mediaElementSource: AudioNode | null = null;
  /**
   * Aborts the playback load in flight when its source is gone. Native reads
   * cannot be cancelled, so a load also checks it after each `await`.
   */
  private loadAbort: AbortController | null = null;
  /** Shared by preloading and repeated `play()` calls: one download. */
  private pendingLoad: Promise<void> | null = null;
  /** The metadata probe whose result may still be applied. */
  private probeAbort: AbortController | null = null;
  /** What the last load reported, `null` until one did. */
  private loadReady: boolean | null = null;
  /**
   * The promises of `play()` calls waiting for the source to load. As on the
   * web, starting resolves them, `pause()` and a new source reject them with
   * `AbortError`, and a failed load with its error.
   */
  private pendingPlays: {
    resolve: () => void;
    reject: (error: Error) => void;
  }[] = [];
  /** Requested before a source was loaded, applied once it is. */
  private seekAwaitingSource: number | null = null;

  readonly handle: InternalAudioTagHandle = {
    play: () => this.play(),
    pause: () => this.pause(),
    seekToTime: (seconds) => this.seekToTime(seconds),
    setVolume: (volume) => this.setVolume(volume),
    setMuted: (muted) => this.setMuted(muted),
    setPlaybackRate: (rate) => this.setPlaybackRate(rate),
    setPreservesPitch: (preservesPitch) =>
      this.setPreservesPitch(preservesPitch),
    getMediaElementSource: () => this.mediaElementSource,
    setMediaElementSource: (mediaElementSource) => {
      this.mediaElementSource = mediaElementSource;
      this.streamSource?.setOutput(mediaElementSource);
    },
  };

  update(props: AudioProps): void {
    const prev = this.props;
    // Taken here and let go in unmount(), which run in that order on a Strict
    // Mode remount and when one tag replaces another, so neither sees it closed.
    const context =
      props.context ?? (this.sharedContext ??= acquireSharedContext());
    const path = resolveSourcePath(props.source);
    const headers = getSourceHeaders(props.source);
    const sourceKey = JSON.stringify([path, headers, !!props.forceDownload]);
    const isNewSource =
      sourceKey !== this.sourceKey || context !== this.context;
    // First, so that events fired below reach the new handlers.
    this.props = props;

    if (isNewSource) {
      // Skipped the first time: a child's layout effect runs before this update,
      // and what it asked for (play, playback rate) has to last.
      if (this.sourceKey !== null) {
        this.releaseSource();
        // As the load algorithm of the web element does; volume, muted and
        // pitch preservation carry over.
        this.setState({ playbackRate: 1 });
      }
      this.sourceKey = sourceKey;
      this.path = path;
      this.headers = headers;
      this.context = context;
      this.setPlayback('idle');
      this.setCurrentTime(0);
    } else if (!!props.loop !== !!prev.loop) {
      this.streamSource?.setLoop(!!props.loop);
    }
    if (props.context) {
      this.releaseSharedContext();
    }

    if (isNewSource || preloadMode(props) !== preloadMode(prev)) {
      if (preloadMode(props) !== 'metadata') {
        this.dropProbe();
      }
      this.refreshReady();
      this.isPreloadDue = true;
    }
  }

  preload(): void {
    if (!this.isPreloadDue) {
      return;
    }
    this.isPreloadDue = false;

    if (this.pendingPlays.length > 0) {
      this.startPendingPlays();
      return;
    }
    if (this.streamSource || this.pendingLoad || this.preloadsNothing()) {
      return;
    }
    if (preloadMode(this.props) === 'metadata') {
      this.probeMetadata();
    } else {
      this.load();
    }
  }

  unmount(): void {
    this.releaseSource();
    this.releaseSharedContext();
    this.sourceKey = null;
  }

  private releaseSharedContext(): void {
    if (this.sharedContext) {
      releaseSharedContext(this.sharedContext);
      this.sharedContext = null;
    }
  }

  // Async, so that a source that fails to start rejects instead of throwing.
  async play(): Promise<void> {
    if (this.playback === 'playing') {
      return;
    }
    if (this.streamSource) {
      this.startPlayback(this.streamSource);
      return;
    }

    const played = new Promise<void>((resolve, reject) => {
      this.pendingPlays.push({ resolve, reject });
    });
    // Without a source yet, preload() starts it after the first update().
    if (this.sourceKey !== null) {
      this.startPendingPlays();
    }
    return played;
  }

  /** Loads the source and starts it for the `play()` calls waiting now. */
  private async startPendingPlays(): Promise<void> {
    const plays = this.pendingPlays;
    await this.load();
    // Settling replaces the array: these calls were paused, belong to a
    // replaced source, failed to load, or playback has already started for them.
    if (plays !== this.pendingPlays) {
      return;
    }
    try {
      if (!this.streamSource) {
        throw new NotSupportedError('The tag has no source to play.');
      }
      this.startPlayback(this.streamSource);
    } catch (error) {
      this.settlePendingPlays(error as Error);
    }
  }

  private startPlayback(source: StreamSourceNode): void {
    source.play();
    this.setPlayback('playing');
    this.props.onPlay?.();
    this.settlePendingPlays();
  }

  /** Resolves the waiting `play()` promises, or rejects them with `error`. */
  private settlePendingPlays(error?: Error): void {
    const plays = this.pendingPlays;
    this.pendingPlays = [];
    for (const play of plays) {
      if (error) {
        play.reject(error);
      } else {
        play.resolve();
      }
    }
  }

  /** Reports a failed load, to `onError` and to the waiting `play()` calls. */
  private failLoad(error: Error): void {
    this.props.onError?.(error);
    this.reportLoad(false);
    this.settlePendingPlays(error);
  }

  pause(): void {
    this.settlePendingPlays(
      new AbortError('The play() request was interrupted by a call to pause().')
    );
    if (this.playback !== 'playing') {
      return;
    }
    this.streamSource?.pause();
    this.setPlayback('paused');
    this.props.onPause?.();
  }

  seekToTime(seconds: number): void {
    const source = this.streamSource;
    const nextTime = clampToTrack(
      seconds,
      source?.getDuration() ?? this.getState().duration
    );
    this.seekAwaitingSource = source ? null : seconds;
    source?.seekToTime(nextTime);
    this.setCurrentTime(nextTime);
    this.props.onPositionChange?.(nextTime);
  }

  setVolume(volume: number): void {
    assertValidVolume(volume);
    this.applyVolume({ volume });
  }

  setMuted(muted: boolean): void {
    this.applyVolume({ muted });
  }

  setPlaybackRate(playbackRate: number): void {
    // Checked even without a source, so a rejected rate never reaches the
    // source created later.
    assertValidPlaybackRate(playbackRate);
    this.streamSource?.setPlaybackRate(playbackRate);
    this.setState({ playbackRate });
  }

  setPreservesPitch(preservesPitch: boolean): void {
    this.streamSource?.setPreservesPitch(preservesPitch);
    this.setState({ preservesPitch });
  }

  protected override setPlayback(playback: Playback): void {
    super.setPlayback(playback);
    this.syncTracking();
  }

  private applyVolume(change: { volume: number } | { muted: boolean }): void {
    this.setState(change);
    const { volume, muted } = this.getState();
    this.streamSource?.setVolume(muted ? 0 : volume);
  }

  /** Subscribes to position and buffering events of the playing source only. */
  private syncTracking(): void {
    const source = this.playback === 'playing' ? this.streamSource : null;
    if (source === this.trackedSource) {
      return;
    }

    this.trackedSource?.stopPositionTracking();
    this.trackedSource?.stopBufferingTracking();
    this.trackedSource = source;
    // A stall in progress when playback stopped, or when the source was
    // replaced, never reports its end.
    this.setBuffering(false);

    source?.startPositionTracking((seconds) => {
      this.setCurrentTime(seconds);
      this.props.onPositionChange?.(seconds);
    });
    source?.startBufferingTracking((buffering) => {
      this.setBuffering(buffering);
      if (buffering) {
        this.props.onWaiting?.();
      } else {
        this.props.onPlaying?.();
      }
    });
  }

  private setStreamSource(streamSource: StreamSourceNode | null): void {
    this.streamSource = streamSource;
    this.syncTracking();
  }

  private releaseSource(): void {
    this.streamSource?.pause();
    this.streamSource?.dispose();
    // Cleared so that play() loads the current source instead of restarting
    // the disposed one.
    this.setStreamSource(null);
    this.loadAbort?.abort();
    this.dropProbe();
    this.settlePendingPlays(
      new AbortError(
        'The play() request was interrupted by a new load request.'
      )
    );
    this.loadReady = null;
    this.pendingLoad = null;
    this.seekAwaitingSource = null;
    this.setState({ duration: 0 });
  }

  /**
   * Probing metadata needs FFmpeg and a remote file (a local one has nothing to
   * fetch); otherwise "metadata" loads nothing up front, like "none".
   */
  private preloadsNothing(): boolean {
    const preload = preloadMode(this.props);
    return (
      preload === 'none' ||
      (preload === 'metadata' &&
        (!isFfmpegEnabled() || !isRemoteHttpUrl(this.path)))
    );
  }

  /**
   * Until a load reports, a source that preloads nothing can be played straight
   * away and any other is still loading.
   */
  private refreshReady(): void {
    this.setState({
      ready: !!this.path && (this.loadReady ?? this.preloadsNothing()),
    });
  }

  private reportLoad(ready: boolean): void {
    this.loadReady = ready;
    this.refreshReady();
  }

  private dropProbe(): void {
    this.probeAbort?.abort();
    this.probeAbort = null;
  }

  private async probeMetadata(): Promise<void> {
    // Its own controller, not the load's: dropping a stale probe must not
    // cancel a playback load that play() started.
    this.dropProbe();
    const { signal } = (this.probeAbort = new AbortController());
    this.props.onLoadStart?.();

    try {
      const duration = await probeDuration(
        this.path,
        this.context.sampleRate,
        this.headers
      );
      if (duration && !signal.aborted) {
        this.setState({ duration });
      }
    } catch {
      // The source can still play without a known duration: not an error for
      // the caller.
    }
    if (!signal.aborted) {
      this.reportLoad(true);
    }
  }

  /** Loads the source, joining the load already in flight when there is one. */
  private load(): Promise<void> {
    if (this.streamSource) {
      return Promise.resolve();
    }
    if (!this.pendingLoad) {
      // Set before the load starts: a play() from onLoadStart has to join it.
      let settle!: (loaded: Promise<void>) => void;
      const load = new Promise<void>((resolve) => {
        settle = resolve;
      });
      this.pendingLoad = load;
      settle(
        this.fetchAndSpawn().finally(() => {
          if (this.pendingLoad === load) {
            this.pendingLoad = null;
          }
        })
      );
      return load;
    }
    return this.pendingLoad;
  }

  private async fetchAndSpawn(): Promise<void> {
    const { path } = this;
    if (!path) {
      return;
    }

    const { signal } = (this.loadAbort = new AbortController());
    this.dropProbe();
    this.reportLoad(false);
    this.props.onLoadStart?.();

    try {
      let data: ArrayBuffer | string = path;
      if (isRemoteHttpUrl(path)) {
        data = await loadRemoteHttpSource(
          path,
          this.headers,
          this.props.forceDownload,
          signal
        );
      } else if (audioAPIModule().isAndroidReleaseAssetName(path)) {
        data = base64ToArrayBuffer(
          await audioAPIModule().native.readAndroidReleaseAssetBytesAsBase64(
            path
          )
        );
      }
      if (signal.aborted) {
        return;
      }

      const streamSource = this.spawnStreamSource(data);
      this.props.onLoad?.();
      this.reportLoad(true);
      // onLoad may have started it already.
      if (this.props.autoPlay && this.playback !== 'playing') {
        this.startPlayback(streamSource);
      }
    } catch (error) {
      if (!signal.aborted) {
        this.failLoad(error as Error);
      }
    }
  }

  /** Creates the node that plays `data`, in place of the one there is. */
  private spawnStreamSource(data: ArrayBuffer | string): StreamSourceNode {
    const { context } = this;
    const { volume, muted, playbackRate, preservesPitch } = this.getState();
    const loop = !!this.props.loop;

    this.streamSource?.dispose();
    const node = context.context.createStreamSource({
      source: data,
      headers: this.headers,
      loop,
      volume: muted ? 0 : volume,
      playbackRate,
      preservesPitch,
    });
    if (!node) {
      throw new NotSupportedError('This file format requires FFmpeg build');
    }

    const streamSource = new StreamSourceNode(context, node);
    const duration = streamSource.getDuration();
    streamSource.attach(() => {
      this.setPlayback('idle');
      this.setCurrentTime(duration);
      // Before the handlers, which may play or seek the tag again.
      try {
        this.spawnStreamSource(data);
      } catch (error) {
        this.failLoad(error as Error);
      }
      // As on the web, where an element that reaches the end fires `pause`
      // before `ended`.
      this.props.onPause?.();
      this.props.onEnded?.();
    });

    streamSource.setOutput(this.mediaElementSource ?? context.destination);
    this.setStreamSource(streamSource);
    this.setState({ duration });
    if (this.seekAwaitingSource != null) {
      // Again, now that the duration that bounds it is known.
      this.seekToTime(this.seekAwaitingSource);
    }
    return streamSource;
  }
}
