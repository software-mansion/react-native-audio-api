import type AudioContext from '../core/AudioContext';
import type AudioNode from '../core/AudioNode';
import { probeDuration } from '../core/AudioFileUtils';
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
import type { AudioProps, InternalAudioTagHandle, PreloadType } from './types';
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
  /** False until `update` applies a source, and again after `unmount`. */
  private isSourceApplied = false;
  private path = '';
  private headers: Record<string, string> | undefined;
  private headersKey = '';
  /** Held while the tag is given no context of its own. */
  private sharedContext: AudioContext | null = null;

  private streamSource: StreamSourceNode | null = null;
  /** The source whose position and buffering events are subscribed to. */
  private trackedSource: StreamSourceNode | null = null;
  private mediaElementSource: AudioNode | null = null;
  /** The fetched source, kept to create a new node after `ended`. */
  private loadedData: ArrayBuffer | string | null = null;
  /**
   * Aborts the playback load in flight when its source is gone. Native reads
   * cannot be cancelled, so a load also checks it after each `await`.
   */
  private loadAbort: AbortController | null = null;
  /** Shared by preloading and repeated `play()` calls: one download. */
  private pendingLoad: Promise<boolean> | null = null;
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
  /** Requested before a source was loaded, applied when playback starts. */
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
    // First, so that events fired below reach the new handlers.
    this.props = { ...props, context };
    const path = resolveSourcePath(props.source);
    const headers = getSourceHeaders(props.source);
    // Compared by content, so an inline `source={{ uri, headers }}` is not
    // taken for a new source on every render of the parent.
    const headersKey = JSON.stringify(headers) ?? '';
    const isNewSource =
      !this.isSourceApplied ||
      path !== this.path ||
      headersKey !== this.headersKey ||
      !!props.forceDownload !== !!prev.forceDownload ||
      context !== prev.context;

    if (isNewSource) {
      // Nothing to release the first time, and a play() from a child's layout
      // effect, which runs before this update, has to stay pending.
      if (this.isSourceApplied) {
        this.releaseSource();
      }
      this.isSourceApplied = true;
      this.path = path;
      this.headers = headers;
      this.headersKey = headersKey;
      this.setPlayback('idle');
      this.setCurrentTime(0);
      // As the load algorithm of the web element does; volume, muted and
      // pitch preservation carry over.
      this.setState({ playbackRate: 1 });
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
      this.preload();
    }
    if (isNewSource && this.pendingPlays.length > 0) {
      this.startPendingPlays();
    }
  }

  unmount(): void {
    this.releaseSource();
    this.releaseSharedContext();
    this.isSourceApplied = false;
  }

  private releaseSharedContext(): void {
    if (this.sharedContext) {
      releaseSharedContext(this.sharedContext);
      this.sharedContext = null;
    }
  }

  play(): Promise<void> {
    if (this.playback !== 'playing' && this.streamSource) {
      this.startPlayback(this.streamSource);
    }
    if (this.playback === 'playing') {
      return Promise.resolve();
    }

    const played = new Promise<void>((resolve, reject) => {
      this.pendingPlays.push({ resolve, reject });
    });
    // Without a source yet, the first update() starts it.
    if (this.isSourceApplied) {
      this.startPendingPlays();
    }
    return played;
  }

  /** Loads the source and starts it for the `play()` calls waiting now. */
  private startPendingPlays(): void {
    const plays = this.pendingPlays;
    this.loadForPlay().then((loaded) => {
      // Settling replaces the array: these calls were paused, belong to a
      // replaced source, or playback has already started for them.
      if (plays !== this.pendingPlays) {
        return;
      }
      if (loaded && this.streamSource) {
        this.startPlayback(this.streamSource);
      } else {
        // Load errors rejected them already; what is left had nothing to load.
        this.settlePendingPlays(
          new NotSupportedError('The source could not be loaded.')
        );
      }
    });
  }

  private startPlayback(source: StreamSourceNode): void {
    if (this.seekAwaitingSource != null) {
      // Bounded only now: the source it was asked for may have replaced
      // another of a different length in the meantime.
      const seconds = clampToTrack(
        this.seekAwaitingSource,
        source.getDuration()
      );
      this.seekAwaitingSource = null;
      source.seekToTime(seconds);
    }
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
    this.loadedData =
      this.loadReady =
      this.loadAbort =
      this.pendingLoad =
      this.seekAwaitingSource =
        null;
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

  private preload(): void {
    const isLoadStarted = this.loadedData != null || this.pendingLoad != null;
    if (!this.path || this.preloadsNothing() || isLoadStarted) {
      return;
    }
    if (preloadMode(this.props) === 'metadata') {
      this.probeMetadata();
    } else {
      this.loadOnce();
    }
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
        this.props.context?.sampleRate,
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
  private loadOnce(): Promise<boolean> {
    if (this.loadedData != null) {
      return Promise.resolve(this.streamSource != null);
    }
    if (this.pendingLoad) {
      return this.pendingLoad;
    }

    const pendingLoad = this.fetchAndActivate().finally(() => {
      if (this.pendingLoad === pendingLoad) {
        this.pendingLoad = null;
      }
    });
    this.pendingLoad = pendingLoad;
    return pendingLoad;
  }

  /** Like `loadOnce`, showing the source as loading until it is. */
  private loadForPlay(): Promise<boolean> {
    if (this.loadedData != null && !this.streamSource) {
      // The data loaded but its node was not created, e.g. the playback rate
      // was rejected: retry with the props as they are now.
      try {
        return Promise.resolve(this.activateLoadedSource());
      } catch (error) {
        this.failLoad(error as Error);
        return Promise.resolve(false);
      }
    }
    if (this.loadedData == null && !this.pendingLoad) {
      this.reportLoad(false);
    }
    return this.loadOnce();
  }

  private async fetchAndActivate(): Promise<boolean> {
    const { path, headers } = this;
    if (!path) {
      return false;
    }

    this.loadAbort?.abort();
    const { signal } = (this.loadAbort = new AbortController());
    this.dropProbe();
    this.props.onLoadStart?.();

    try {
      let loadedData: ArrayBuffer | string;
      if (isRemoteHttpUrl(path)) {
        loadedData = await loadRemoteHttpSource(
          path,
          headers,
          this.props.forceDownload ?? false,
          signal
        );
      } else if (audioAPIModule().isAndroidReleaseAssetName(path)) {
        const base64Payload =
          await audioAPIModule().native.readAndroidReleaseAssetBytesAsBase64(
            path
          );
        loadedData = base64ToArrayBuffer(base64Payload);
      } else {
        loadedData = path;
      }

      if (signal.aborted) {
        return false;
      }

      this.loadedData = loadedData;
      if (!this.activateLoadedSource()) {
        return false;
      }
      if (this.props.autoPlay) {
        // Left unhandled: with the source there, it resolves at once.
        this.play();
      }
      return true;
    } catch (error) {
      if (!signal.aborted) {
        this.failLoad(error as Error);
      }
      return false;
    }
  }

  private activateLoadedSource(): boolean {
    if (!this.spawnStreamSource()) {
      return false;
    }
    this.props.onLoad?.();
    this.reportLoad(true);
    return true;
  }

  private spawnStreamSource(): boolean {
    const { context } = this.props;
    const { loadedData } = this;
    if (!context || loadedData == null) {
      return false;
    }

    this.streamSource?.dispose();
    const { volume, muted, playbackRate, preservesPitch } = this.getState();
    const loop = this.props.loop ?? false;
    const effectiveVolume = muted ? 0 : volume;

    const node = context.context.createStreamSource({
      source: loadedData,
      headers: this.headers,
      loop,
      volume: effectiveVolume,
      playbackRate,
      preservesPitch,
    });
    if (!node) {
      const error = new NotSupportedError(
        'This file format requires FFmpeg build'
      );
      this.props.onError?.(error);
      this.settlePendingPlays(error);
      return false;
    }

    const streamSource = new StreamSourceNode(context, node);
    const { duration } = streamSource.attach({
      loop,
      onEnded: () => {
        this.setPlayback('idle');
        this.setCurrentTime(duration);
        // As on the web, where an element that reaches the end fires `pause`
        // before `ended`.
        this.props.onPause?.();
        this.props.onEnded?.();
        this.spawnStreamSource();
      },
    });

    streamSource.setOutput(this.mediaElementSource ?? context.destination);
    this.setStreamSource(streamSource);
    this.setState({ duration });
    return true;
  }
}
