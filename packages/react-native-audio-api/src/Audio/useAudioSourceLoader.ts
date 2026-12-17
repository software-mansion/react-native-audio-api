import {
  RefObject,
  useCallback,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react';

import type AudioNode from '../core/AudioNode';
import type BaseAudioContext from '../core/BaseAudioContext';
import { probeDuration } from '../core/AudioFileUtils';
import { NotSupportedError } from '../errors';
import { audioAPIModule } from '../module';
import { isFfmpegEnabled } from '../utils/flags';
import { base64ToArrayBuffer } from '../utils';
import {
  isRemoteHttpUrl,
  loadRemoteHttpSource,
} from '../utils/remoteHttpSource';
import { StreamSourceNode } from './StreamSourceNode';
import type { AudioSource, PreloadType } from './types';
import { getSourceHeaders } from './utils';

type UseAudioSourceLoaderParams = {
  context: BaseAudioContext | undefined;
  path: string;
  source: AudioSource;
  preloadMode: PreloadType;
  forceDownload: boolean;
  loop: boolean;
  playbackRate: number;
  preservesPitch: boolean;
  autoPlay: boolean;
  effectiveVolumeRef: RefObject<number>;
  onLoadStart: () => void;
  onLoad: () => void;
  onError: (error: Error) => void;
  onEnded: (duration: number) => void;
  onAutoPlay: () => void;
  /**
   * Called when another source replaces the current one, before the layout
   * effects of parent components run.
   */
  onSourceReplaced: () => void;
};

type UseAudioSourceLoaderResult = {
  streamSourceRef: RefObject<StreamSourceNode | null>;
  /**
   * What `streamSourceRef` holds, as state, for effects that have to run again
   * when the source is replaced.
   */
  streamSource: StreamSourceNode | null;
  /** The tag's media element node, or `null` until one is created. */
  mediaElementSourceRef: RefObject<AudioNode | null>;
  setMediaElementSource: (mediaElementSource: AudioNode) => void;
  ready: boolean;
  duration: number;
  loadForPlayback: () => Promise<boolean>;
};

/**
 * Returns the same headers object for as long as its content is unchanged, so
 * an inline `source={{ uri, headers }}` is not taken for a new source on every
 * render of the parent.
 */
function useContentStableHeaders(
  source: AudioSource
): Record<string, string> | undefined {
  const serializedHeaders = JSON.stringify(getSourceHeaders(source));

  return useMemo(
    () => (serializedHeaders ? JSON.parse(serializedHeaders) : undefined),
    [serializedHeaders]
  );
}

export function useAudioSourceLoader({
  context,
  path,
  source,
  preloadMode,
  forceDownload,
  loop,
  playbackRate,
  preservesPitch,
  autoPlay,
  effectiveVolumeRef,
  onLoadStart,
  onLoad,
  onError,
  onEnded,
  onAutoPlay,
  onSourceReplaced,
}: UseAudioSourceLoaderParams): UseAudioSourceLoaderResult {
  // Probing metadata needs FFmpeg and a remote file (a local one has nothing
  // to fetch); otherwise "metadata" loads nothing up front, like "none".
  const preloadsNothing =
    preloadMode === 'none' ||
    (preloadMode === 'metadata' &&
      (!isFfmpegEnabled() || !isRemoteHttpUrl(path)));

  // What the last load reported, and for which path. Until a load reports for
  // the current path, a source that preloads nothing can be played straight
  // away and any other is still loading.
  const [loadReport, setLoadReport] = useState<{
    path: string;
    ready: boolean;
  } | null>(null);
  const ready =
    !!path && (loadReport?.path === path ? loadReport.ready : preloadsNothing);
  const [duration, setDuration] = useState(0);

  const streamSourceRef = useRef<StreamSourceNode>(null);
  const [activeStreamSource, setActiveStreamSource] =
    useState<StreamSourceNode | null>(null);
  const mediaElementSourceRef = useRef<AudioNode | null>(null);
  const sourceRef = useRef<ArrayBuffer | string | null>(null);
  /**
   * Identifies the newest load. A load that finds a different value after an
   * `await` was replaced by a later one, or its source is gone, and has to
   * leave the state alone.
   */
  const loadGenerationRef = useRef(0);
  const pendingPlaybackLoadRef = useRef<Promise<boolean> | null>(null);
  const fullDataFetched = useRef(false);

  // Read when a source is created, so that changing them does not reload it.
  const loopRef = useRef(loop);
  const autoPlayRef = useRef(autoPlay);
  const playbackRateRef = useRef(playbackRate);
  const preservesPitchRef = useRef(preservesPitch);
  useEffect(() => {
    loopRef.current = loop;
    autoPlayRef.current = autoPlay;
    playbackRateRef.current = playbackRate;
    preservesPitchRef.current = preservesPitch;
  }, [loop, autoPlay, playbackRate, preservesPitch]);

  const headers = useContentStableHeaders(source);

  const setMediaElementSource = useCallback((mediaElementSource: AudioNode) => {
    mediaElementSourceRef.current = mediaElementSource;
    streamSourceRef.current?.setOutput(mediaElementSource);
  }, []);

  const disposeSource = useCallback(() => {
    streamSourceRef.current?.pause();
    streamSourceRef.current?.dispose();
    // Cleared so that play() loads the current source instead of restarting
    // the disposed one.
    streamSourceRef.current = null;
    setActiveStreamSource(null);
    sourceRef.current = null;
    setLoadReport(null);
    loadGenerationRef.current += 1;
    pendingPlaybackLoadRef.current = null;
    setDuration(0);
    fullDataFetched.current = false;
  }, []);

  const spawnStreamSource = useCallback((): boolean => {
    const spawn = (): boolean => {
      const nextSource = sourceRef.current;
      if (!context || !nextSource) {
        return false;
      }

      streamSourceRef.current?.dispose();
      const initialVolume = effectiveVolumeRef.current;
      const initialPlaybackRate = playbackRateRef.current;
      const initialPreservesPitch = preservesPitchRef.current;

      const node = context.context.createStreamSource({
        source: nextSource,
        headers,
        loop: loopRef.current,
        volume: initialVolume,
        playbackRate: initialPlaybackRate,
        preservesPitch: initialPreservesPitch,
      });
      if (!node) {
        onError(
          new NotSupportedError('This file format requires FFmpeg build')
        );
        return false;
      }

      const streamSource = new StreamSourceNode(context, node);
      const { duration: nextDuration } = streamSource.attach({
        loop: loopRef.current,
        onEnded: () => {
          onEnded(nextDuration);
          spawn();
        },
      });

      streamSource.setVolume(initialVolume);
      streamSource.setPlaybackRate(initialPlaybackRate);
      streamSource.setPreservesPitch(initialPreservesPitch);
      streamSource.setOutput(
        mediaElementSourceRef.current ?? context.destination
      );
      streamSourceRef.current = streamSource;
      setActiveStreamSource(streamSource);
      setDuration(nextDuration);

      return true;
    };

    return spawn();
  }, [context, effectiveVolumeRef, headers, onEnded, onError]);

  /** Creates the node for the loaded data and reports the source as loaded. */
  const activateLoadedSource = useCallback((): boolean => {
    if (!spawnStreamSource()) {
      return false;
    }
    onLoad();
    setLoadReport({ path, ready: true });
    return true;
  }, [onLoad, path, spawnStreamSource]);

  const loadPlaybackSource = useCallback(async (): Promise<boolean> => {
    if (!path) {
      return false;
    }

    const loadGeneration = ++loadGenerationRef.current;
    const isSuperseded = () => loadGeneration !== loadGenerationRef.current;
    onLoadStart();

    try {
      let loadedSource: ArrayBuffer | string;
      if (isRemoteHttpUrl(path)) {
        loadedSource = await loadRemoteHttpSource(path, headers, forceDownload);
      } else if (audioAPIModule().isAndroidReleaseAssetName(path)) {
        const base64Payload =
          await audioAPIModule().native.readAndroidReleaseAssetBytesAsBase64(
            path
          );
        loadedSource = base64ToArrayBuffer(base64Payload);
      } else {
        loadedSource = path;
      }

      if (isSuperseded()) {
        return false;
      }

      sourceRef.current = loadedSource;
      fullDataFetched.current = true;

      if (!activateLoadedSource()) {
        return false;
      }
      if (autoPlayRef.current) {
        onAutoPlay();
      }
      return true;
    } catch (error) {
      if (!isSuperseded()) {
        onError(error as Error);
        setLoadReport({ path, ready: false });
      }
      return false;
    }
  }, [
    activateLoadedSource,
    forceDownload,
    headers,
    onAutoPlay,
    onError,
    onLoadStart,
    path,
  ]);

  /**
   * Resolves with what the probe found, or `null` when a later load replaced
   * this one and its result has to be dropped.
   */
  const probeMetadataOnly = useCallback(async (): Promise<{
    ready: boolean;
    duration?: number | null;
  } | null> => {
    const loadGeneration = ++loadGenerationRef.current;
    const isSuperseded = () => loadGeneration !== loadGenerationRef.current;
    onLoadStart();

    try {
      const probedDuration = await probeDuration(
        path,
        context?.sampleRate,
        headers
      );

      return isSuperseded() ? null : { ready: true, duration: probedDuration };
    } catch (error) {
      if (isSuperseded()) {
        return null;
      }
      onError(error as Error);
      return { ready: false };
    }
  }, [context, headers, onError, onLoadStart, path]);

  /**
   * Loads the source for playback, joining the load already in flight when
   * there is one, so that preloading and repeated play() calls share a single
   * download.
   */
  const loadForPlayback = useCallback((): Promise<boolean> => {
    if (fullDataFetched.current) {
      return Promise.resolve(streamSourceRef.current != null);
    }

    if (pendingPlaybackLoadRef.current) {
      return pendingPlaybackLoadRef.current;
    }

    const pendingLoad = loadPlaybackSource().finally(() => {
      if (pendingPlaybackLoadRef.current === pendingLoad) {
        pendingPlaybackLoadRef.current = null;
      }
    });
    pendingPlaybackLoadRef.current = pendingLoad;

    return pendingLoad;
  }, [loadPlaybackSource]);

  // A play() that has to download the source first shows it as loading until
  // the download finishes.
  const loadForPlay = useCallback((): Promise<boolean> => {
    if (fullDataFetched.current && !streamSourceRef.current) {
      // The data loaded but its node was not created, e.g. the playback rate
      // was rejected: retry with the options as they are now.
      try {
        return Promise.resolve(activateLoadedSource());
      } catch (error) {
        onError(error as Error);
        setLoadReport({ path, ready: false });
        return Promise.resolve(false);
      }
    }
    if (!fullDataFetched.current && !pendingPlaybackLoadRef.current) {
      setLoadReport({ path, ready: false });
    }
    return loadForPlayback();
  }, [activateLoadedSource, loadForPlayback, onError, path]);

  // Replaces the previous source during the commit, so that a play() from a
  // parent's layout effect already loads the new one. Compares instead of
  // disposing in the cleanup, which also runs when a Suspense boundary hides
  // the tag, where playback goes on. `loadForPlayback` changes with everything
  // a source is loaded from.
  const currentLoaderRef = useRef(loadForPlayback);
  useLayoutEffect(() => {
    if (currentLoaderRef.current !== loadForPlayback) {
      currentLoaderRef.current = loadForPlayback;
      disposeSource();
      onSourceReplaced();
    }
  }, [disposeSource, loadForPlayback, onSourceReplaced]);

  useEffect(() => disposeSource, [disposeSource]);

  useEffect(() => {
    const isLoadStarted =
      fullDataFetched.current || pendingPlaybackLoadRef.current != null;

    if (path && !preloadsNothing && !isLoadStarted) {
      if (preloadMode === 'metadata') {
        probeMetadataOnly().then((probe) => {
          if (!probe) {
            return;
          }
          if (probe.duration) {
            setDuration(probe.duration);
          }
          setLoadReport({ path, ready: probe.ready });
        });
      } else {
        loadForPlayback();
      }
    }
  }, [loadForPlayback, path, preloadMode, preloadsNothing, probeMetadataOnly]);

  return {
    streamSourceRef,
    streamSource: activeStreamSource,
    mediaElementSourceRef,
    setMediaElementSource,
    ready,
    duration,
    loadForPlayback: loadForPlay,
  };
}
