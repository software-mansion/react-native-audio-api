import {
  Dispatch,
  RefObject,
  SetStateAction,
  useCallback,
  useEffect,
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
import { resolveLocalFilePath } from '../utils/paths';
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
  const isFetchingCancelled = useRef(false);
  const fullDataFetched = useRef(false);

  /* oxlint-disable react/refs -- latest-value refs read only from loader callbacks; the Audio tag React Compiler pass is a follow-up */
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
  /* oxlint-enable react/refs */

  const setMediaElementSource = useCallback((mediaElementSource: AudioNode) => {
    mediaElementSourceRef.current = mediaElementSource;
    fileSourceRef.current?.setOutput(mediaElementSource);
  }, []);

  const disposeSource = useCallback(() => {
    fileSourceRef.current?.stopPositionTracking();
    fileSourceRef.current?.dispose();
    sourceRef.current = null;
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
      headers: getSourceHeaders(source),
      loop,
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
      loop,
      onEnded: () => {
        onEndedRef.current(nextDuration);
        // oxlint-disable-next-line react/immutability -- respawns through this render's own callback after the source ends
        spawnFileSource();
      },
    });

    fileSource.setVolume(initialVolume);
    fileSource.setPlaybackRate(initialPlaybackRate);
    fileSource.setPreservesPitch(initialPreservesPitch);
    fileSource.setOutput(mediaElementSourceRef.current ?? context.destination);
    fileSourceRef.current = fileSource;
    setDuration(nextDuration);
    onLoadRef.current();

    if (autoPlay) {
      onAutoPlayRef.current();
    }

    return true;
  }, [autoPlay, context, effectiveVolumeRef, loop, source]);

  const loadPlaybackSource = useCallback(async (): Promise<boolean> => {
    if (!path) {
      return false;
    }

    isFetchingCancelled.current = false;
    setReady(false);
    onLoadStartRef.current();

    const headers = getSourceHeaders(source);

    try {
      if (isRemoteHttpUrl(path)) {
        sourceRef.current = await loadRemoteHttpSource(
          path,
          headers,
          forceDownload
        );
      } else if (
        Platform.OS === 'android' &&
        !__DEV__ &&
        !path.startsWith('file://')
      ) {
        const base64Payload =
          await NativeAudioAPIModule.readAndroidReleaseAssetBytesAsBase64(path);
        sourceRef.current = base64ToArrayBuffer(base64Payload);
      } else if (path.startsWith('file://')) {
        sourceRef.current = resolveLocalFilePath(path);
      } else {
        sourceRef.current = path;
      }

      fullDataFetched.current = true;

      if (!isFetchingCancelled.current && spawnFileSource()) {
        setReady(true);
        return true;
      }

      return false;
    } catch (error) {
      if (!isFetchingCancelled.current) {
        onErrorRef.current(error as Error);
      }
      setReady(false);
      return false;
    }
  }, [forceDownload, path, source, spawnFileSource]);

  const probeMetadataOnly = useCallback(async (): Promise<void> => {
    if (!isRemoteHttpUrl(path)) {
      setReady(true);
      return;
    }

    isFetchingCancelled.current = false;
    setReady(false);
    onLoadStartRef.current();

    const headers = getSourceHeaders(source);

    try {
      const probedDuration = await probeDuration(
        path,
        context?.sampleRate,
        headers
      );

      if (probedDuration && !isFetchingCancelled.current) {
        setDuration(probedDuration);
      }
      setReady(true);
    } catch (error) {
      if (!isFetchingCancelled.current) {
        onErrorRef.current(error as Error);
      }
      setReady(false);
    }
    // oxlint-disable-next-line react/preserve-manual-memoization -- reprobe on a sample-rate change, not on every context object
  }, [context?.sampleRate, path, source]);

  const loadForPlayback = useCallback(async (): Promise<boolean> => {
    if (fullDataFetched.current) {
      return fileSourceRef.current != null;
    }

    return loadPlaybackSource();
  }, [loadPlaybackSource]);

  useEffect(() => {
    isFetchingCancelled.current = false;
    fullDataFetched.current = false;

    if (!path) {
      // oxlint-disable-next-line react/set-state-in-effect -- source changes are an external sync (native file source creation sets ready/duration); the Audio tag React Compiler pass is a follow-up
      setReady(false);
      setDuration(0);
      disposeSource();
      return () => {
        isFetchingCancelled.current = true;
        disposeSource();
      };
    }

    if (preloadMode === 'none') {
      setReady(true);
      return () => {
        isFetchingCancelled.current = true;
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
        isFetchingCancelled.current = true;
        disposeSource();
      };
    }

    loadPlaybackSource();

    return () => {
      isFetchingCancelled.current = true;
      disposeSource();
    };
  }, [disposeSource, loadPlaybackSource, path, preloadMode, probeMetadataOnly]);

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
