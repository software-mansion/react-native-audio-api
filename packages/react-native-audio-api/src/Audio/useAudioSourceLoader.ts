import {
  Dispatch,
  RefObject,
  SetStateAction,
  useCallback,
  useEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import { Platform } from 'react-native';

import type AudioNode from '../core/AudioNode';
import type BaseAudioContext from '../core/BaseAudioContext';
import { probeDuration } from '../core/AudioFileUtils';
import { NotSupportedError } from '../errors';
import { NativeAudioAPIModule } from '../specs';
import { isFfmpegEnabled } from '../utils/flags';
import { base64ToArrayBuffer } from '../utils';
import {
  isRemoteHttpUrl,
  loadRemoteHttpSource,
} from '../utils/remoteHttpSource';
import { AudioFileSourceNode } from './AudioFileSourceNode';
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
};

type UseAudioSourceLoaderResult = {
  fileSourceRef: RefObject<AudioFileSourceNode | null>;
  /** The tag's media element node, or `null` until one is created. */
  mediaElementSourceRef: RefObject<AudioNode | null>;
  setMediaElementSource: (mediaElementSource: AudioNode) => void;
  ready: boolean;
  duration: number;
  setDuration: Dispatch<SetStateAction<number>>;
  loadForPlayback: () => Promise<boolean>;
  disposeSource: () => void;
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
}: UseAudioSourceLoaderParams): UseAudioSourceLoaderResult {
  const [ready, setReady] = useState(false);
  const [duration, setDuration] = useState(0);

  const fileSourceRef = useRef<AudioFileSourceNode>(null);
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

  const onLoadStartRef = useRef(onLoadStart);
  onLoadStartRef.current = onLoadStart;
  const onLoadRef = useRef(onLoad);
  onLoadRef.current = onLoad;
  const onErrorRef = useRef(onError);
  onErrorRef.current = onError;
  const onEndedRef = useRef(onEnded);
  onEndedRef.current = onEnded;
  const onAutoPlayRef = useRef(onAutoPlay);
  onAutoPlayRef.current = onAutoPlay;
  const playbackRateRef = useRef(playbackRate);
  playbackRateRef.current = playbackRate;
  const preservesPitchRef = useRef(preservesPitch);
  preservesPitchRef.current = preservesPitch;
  // Read when a source is created, so that changing them does not reload it.
  const loopRef = useRef(loop);
  const autoPlayRef = useRef(autoPlay);
  useEffect(() => {
    loopRef.current = loop;
    autoPlayRef.current = autoPlay;
  }, [loop, autoPlay]);

  const headers = useContentStableHeaders(source);

  const setMediaElementSource = useCallback((mediaElementSource: AudioNode) => {
    mediaElementSourceRef.current = mediaElementSource;
    fileSourceRef.current?.setOutput(mediaElementSource);
  }, []);

  const disposeSource = useCallback(() => {
    fileSourceRef.current?.pause();
    fileSourceRef.current?.dispose();
    // Cleared so that play() loads the current source instead of restarting
    // the disposed one.
    fileSourceRef.current = null;
    sourceRef.current = null;
    loadGenerationRef.current += 1;
    pendingPlaybackLoadRef.current = null;
    setDuration(0);
    fullDataFetched.current = false;
  }, []);

  const spawnFileSource = useCallback((): boolean => {
    const nextSource = sourceRef.current;
    if (!context || !nextSource) {
      return false;
    }

    fileSourceRef.current?.dispose();
    const initialVolume = effectiveVolumeRef.current;
    const initialPlaybackRate = playbackRateRef.current;
    const initialPreservesPitch = preservesPitchRef.current;

    const node = context.context.createFileSource({
      source: nextSource,
      headers,
      loop: loopRef.current,
      volume: initialVolume,
      playbackRate: initialPlaybackRate,
      preservesPitch: initialPreservesPitch,
    });
    if (!node) {
      onErrorRef.current(
        new NotSupportedError('This file format requires FFmpeg build')
      );
      return false;
    }

    const fileSource = new AudioFileSourceNode(context, node);
    const { duration: nextDuration } = fileSource.attach({
      loop: loopRef.current,
      onEnded: () => {
        onEndedRef.current(nextDuration);
        spawnFileSource();
      },
    });

    fileSource.setVolume(initialVolume);
    fileSource.setPlaybackRate(initialPlaybackRate);
    fileSource.setPreservesPitch(initialPreservesPitch);
    fileSource.setOutput(mediaElementSourceRef.current ?? context.destination);
    fileSourceRef.current = fileSource;
    setDuration(nextDuration);

    return true;
  }, [context, effectiveVolumeRef, headers]);

  const loadPlaybackSource = useCallback(async (): Promise<boolean> => {
    if (!path) {
      return false;
    }

    const loadGeneration = ++loadGenerationRef.current;
    const isSuperseded = () => loadGeneration !== loadGenerationRef.current;
    setReady(false);
    onLoadStartRef.current();

    try {
      let loadedSource: ArrayBuffer | string;
      if (isRemoteHttpUrl(path)) {
        loadedSource = await loadRemoteHttpSource(path, headers, forceDownload);
      } else if (
        Platform.OS === 'android' &&
        !__DEV__ &&
        !path.startsWith('file://')
      ) {
        const base64Payload =
          await NativeAudioAPIModule.readAndroidReleaseAssetBytesAsBase64(path);
        loadedSource = base64ToArrayBuffer(base64Payload);
      } else if (path.startsWith('file://')) {
        loadedSource = path.replace('file://', '');
      } else {
        loadedSource = path;
      }

      if (isSuperseded()) {
        return false;
      }

      sourceRef.current = loadedSource;
      fullDataFetched.current = true;

      if (spawnFileSource()) {
        onLoadRef.current();
        if (autoPlayRef.current) {
          onAutoPlayRef.current();
        }
        setReady(true);
        return true;
      }

      return false;
    } catch (error) {
      if (!isSuperseded()) {
        onErrorRef.current(error as Error);
        setReady(false);
      }
      return false;
    }
  }, [forceDownload, headers, path, spawnFileSource]);

  const probeMetadataOnly = useCallback(async (): Promise<void> => {
    if (!isRemoteHttpUrl(path)) {
      setReady(true);
      return;
    }

    const loadGeneration = ++loadGenerationRef.current;
    const isSuperseded = () => loadGeneration !== loadGenerationRef.current;
    setReady(false);
    onLoadStartRef.current();

    try {
      const probedDuration = await probeDuration(
        path,
        context?.sampleRate,
        headers
      );

      if (isSuperseded()) {
        return;
      }

      if (probedDuration) {
        setDuration(probedDuration);
      }
      setReady(true);
    } catch (error) {
      if (!isSuperseded()) {
        onErrorRef.current(error as Error);
        setReady(false);
      }
    }
  }, [context?.sampleRate, headers, path]);

  /**
   * Loads the source for playback, joining the load already in flight when
   * there is one, so that preloading and repeated play() calls share a single
   * download.
   */
  const loadForPlayback = useCallback((): Promise<boolean> => {
    if (fullDataFetched.current) {
      return Promise.resolve(fileSourceRef.current != null);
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

  useEffect(() => {
    fullDataFetched.current = false;

    if (!path) {
      setReady(false);
      setDuration(0);
      disposeSource();
      return () => {
        disposeSource();
      };
    }

    if (preloadMode === 'none') {
      setReady(true);
      return () => {
        disposeSource();
      };
    }

    if (preloadMode === 'metadata') {
      if (!isFfmpegEnabled()) {
        setReady(true);
      } else {
        probeMetadataOnly();
      }

      return () => {
        disposeSource();
      };
    }

    loadForPlayback();

    return () => {
      disposeSource();
    };
  }, [disposeSource, loadForPlayback, path, preloadMode, probeMetadataOnly]);

  return {
    fileSourceRef,
    mediaElementSourceRef,
    setMediaElementSource,
    ready,
    duration,
    setDuration,
    loadForPlayback,
    disposeSource,
  };
}
