import React, {
  useCallback,
  useEffect,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import { View } from 'react-native';

import type {
  AudioTagHandle,
  AudioProps,
  AudioTagPlaybackState,
} from './types';

import { AudioComponentContext } from './AudioTagContext';
import {
  useStableAudioProps,
  resolveSourcePath,
  usePropWithOverride,
} from './utils';
import AudioControls from './controls/AudioControls';
import { useAudioSourceLoader } from './useAudioSourceLoader';
import { RangeError } from '../errors';

/**
 * Moves a seek target into the track, as the web `<audio>` element does for
 * `currentTime`, instead of rejecting it.
 *
 * @param duration - Track length in seconds; zero or less when unknown, which
 *   leaves the target without an upper bound.
 */
function clampToTrack(seconds: number, duration: number): number {
  const startBoundedSeconds = Math.max(0, seconds);
  return duration > 0
    ? Math.min(startBoundedSeconds, duration)
    : startBoundedSeconds;
}

/**
 * React counterpart of the web `<audio>` element. Plays a local, bundled or
 * remote `source`, exposes the familiar `controls`, `autoPlay`, `loop`,
 * `muted`, `preload` and `volume` props, and reports progress and lifecycle
 * through `onLoad`, `onPositionChange`, `onEnded` and friends. The `ref` is an
 * `AudioTagHandle` with `play`, `pause`, `seekToTime` and setters for volume,
 * mute and playback rate.
 *
 * @see https://docs.swmansion.com/react-native-audio-api/docs/sources/audio-tag
 *
 * Remote http(s) sources are streamed over HTTP byte ranges, and HLS (.m3u8)
 * playlists play at all, only when the native build includes FFmpeg. Without
 * it every remote file is downloaded in full before playback and an HLS
 * source rejects with `NotSupportedError`.
 * @see https://docs.swmansion.com/react-native-audio-api/docs/other/build-time-flags#enableffmpeg
 */
const Audio = React.memo(
  React.forwardRef<AudioTagHandle, AudioProps>((props, ref) => {
    const { children } = props;
    const {
      autoPlay,
      controls,
      loop,
      muted,
      preload,
      forceDownload,
      source,
      playbackRate,
      preservesPitch,
      volume,
      context,
      onLoadStart,
      onLoad,
      onError,
      onPositionChange,
      onEnded: onEndedCallback,
      onPlay,
      onPause,
      onVolumeChange,
      onWaiting,
      onPlaying,
    } = useStableAudioProps(props);
    const [unmutedVolume, setVolumeState] = usePropWithOverride(volume);
    const [effectiveMutedState, setMutedState] = usePropWithOverride(muted);
    const [effectivePlaybackRate, setPlaybackRateState] =
      usePropWithOverride(playbackRate);
    const [ready, setReady] = useState(false);
    const [playbackState, setPlaybackState] =
      useState<AudioTagPlaybackState>('idle');
    const [isBuffering, setIsBuffering] = useState(false);
    const [currentTime, setCurrentTime] = useState(0);

    // Derived rather than folded into playbackState directly, so the
    // buffering-subscription effect below isn't torn down on every stall.
    const publicPlaybackState = useMemo<AudioTagPlaybackState>(
      () =>
        playbackState === 'playing' && isBuffering
          ? 'buffering'
          : playbackState,
      [playbackState, isBuffering]
    );

    const path = useMemo(() => resolveSourcePath(source), [source]);

    const lastEffectiveVolumeRef = useRef(muted ? 0 : volume);

    useEffect(() => {
      return () => {
        fileSourceRef.current?.disconnect();
        fileSourceRef.current?.pause();
        fileSourceRef.current?.dispose();
        fileSourceRef.current = null;
      };
    }, []); // eslint-disable-line react-hooks/exhaustive-deps

    const effectiveVolumeState = effectiveMutedState ? 0 : unmutedVolume;

    const effectiveVolumeRef = useRef(effectiveVolumeState);
    effectiveVolumeRef.current = effectiveVolumeState;

    const playRef = useRef<() => void>(() => {});
    const handleAutoPlay = useCallback(() => {
      playRef.current();
    }, []);
    const handleEnded = useCallback(
      (endedDuration: number) => {
        setPlaybackState('idle');
        setCurrentTime(endedDuration);
        onEndedCallback();
      },
      [onEndedCallback]
    );

    /**
     * Position requested by seekToTime() while no source was loaded, applied
     * when playback starts. `null` when there is none.
     */
    const seekTimeAwaitingSourceRef = useRef<number | null>(null);

    // Declared before the loader so it runs first: the loader's effect may
    // auto-play the new source synchronously, and that state has to win.
    useEffect(() => {
      setPlaybackState('idle');
      setCurrentTime(0);
      seekTimeAwaitingSourceRef.current = null;
    }, [path]);

    const {
      fileSourceRef,
      mediaElementSourceRef,
      setMediaElementSource,
      ready: loaderReady,
      duration,
      loadForPlayback,
    } = useAudioSourceLoader({
      context,
      path,
      source,
      preloadMode: preload,
      forceDownload,
      loop,
      playbackRate: effectivePlaybackRate,
      preservesPitch,
      autoPlay,
      effectiveVolumeRef,
      onLoadStart,
      onLoad,
      onError,
      onEnded: handleEnded,
      onAutoPlay: handleAutoPlay,
    });

    useEffect(() => {
      setReady(loaderReady);
    }, [loaderReady]);

    useLayoutEffect(() => {
      fileSourceRef.current?.setVolume(effectiveVolumeState);
    }, [effectiveVolumeState, fileSourceRef]);

    /**
     * True while a play() call waits for the source to load. pause() clears it,
     * and so does the first play() to start the source, so the load finishing
     * neither overrides a pause nor starts playback twice.
     */
    const isPlayPendingRef = useRef(false);

    const play = useCallback(async () => {
      if (!fileSourceRef.current) {
        isPlayPendingRef.current = true;
        const loaded = await loadForPlayback();
        if (!loaded || !isPlayPendingRef.current) {
          return;
        }
      }

      if (!fileSourceRef.current) {
        return;
      }

      isPlayPendingRef.current = false;
      const seekTimeAwaitingSource = seekTimeAwaitingSourceRef.current;
      if (seekTimeAwaitingSource !== null) {
        seekTimeAwaitingSourceRef.current = null;
        fileSourceRef.current.seekToTime(
          clampToTrack(
            seekTimeAwaitingSource,
            fileSourceRef.current.getDuration()
          )
        );
      }
      fileSourceRef.current.play();
      setPlaybackState('playing');
      onPlay();
    }, [fileSourceRef, loadForPlayback, onPlay]);

    playRef.current = () => {
      play();
    };

    const pause = useCallback(() => {
      isPlayPendingRef.current = false;
      fileSourceRef.current?.pause();
      setPlaybackState('paused');
      onPause();
    }, [onPause, fileSourceRef]);

    const setPlaybackRate = useCallback(
      (nextPlaybackRate: number) => {
        fileSourceRef.current?.setPlaybackRate(nextPlaybackRate);
        // Kept so the rate survives the node being replaced after `ended`.
        setPlaybackRateState(nextPlaybackRate);
      },
      [fileSourceRef, setPlaybackRateState]
    );

    const seekToTime = useCallback(
      (seconds: number) => {
        if (!Number.isFinite(seconds)) {
          throw new RangeError('seekToTime must be a finite number.');
        }

        const fileSource = fileSourceRef.current;
        const nextTime = clampToTrack(
          seconds,
          fileSource?.getDuration() ?? duration
        );
        if (fileSource) {
          fileSource.seekToTime(nextTime);
        } else {
          seekTimeAwaitingSourceRef.current = nextTime;
        }
        setCurrentTime(nextTime);
        onPositionChange(nextTime);
      },
      [duration, setCurrentTime, onPositionChange, fileSourceRef]
    );

    useEffect(() => {
      if (lastEffectiveVolumeRef.current !== effectiveVolumeState) {
        lastEffectiveVolumeRef.current = effectiveVolumeState;
        onVolumeChange(effectiveVolumeState);
      }
    }, [onVolumeChange, effectiveVolumeState]);

    useEffect(() => {
      fileSourceRef.current?.setLoop(loop);
    }, [loop, fileSourceRef]);

    useEffect(() => {
      fileSourceRef.current?.setPlaybackRate(effectivePlaybackRate);
    }, [effectivePlaybackRate, fileSourceRef]);

    useEffect(() => {
      fileSourceRef.current?.setPreservesPitch(preservesPitch);
    }, [preservesPitch, fileSourceRef]);

    useEffect(() => {
      if (playbackState !== 'playing') {
        return;
      }

      const fileSource = fileSourceRef.current;
      fileSource?.startPositionTracking((seconds) => {
        setCurrentTime(seconds);
        onPositionChange(seconds);
      });

      return () => {
        fileSource?.stopPositionTracking();
      };
    }, [onPositionChange, playbackState, fileSourceRef]);

    useEffect(() => {
      if (playbackState !== 'playing') {
        // Not an active stall (paused/idle/ended) — clear any stale flag from
        // a stall that was in progress when playback stopped.
        setIsBuffering(false);
        return;
      }

      const fileSource = fileSourceRef.current;
      fileSource?.startBufferingTracking((buffering) => {
        setIsBuffering(buffering);
        if (buffering) {
          onWaiting();
        } else {
          onPlaying();
        }
      });

      return () => {
        fileSource?.stopBufferingTracking();
      };
    }, [onWaiting, onPlaying, playbackState, fileSourceRef]);

    useImperativeHandle(
      ref,
      () => ({
        play,
        pause,
        seekToTime,
        setVolume: setVolumeState,
        setMuted: setMutedState,
        setPlaybackRate,
        getMediaElementSource: () => mediaElementSourceRef.current,
        setMediaElementSource,
      }),
      [
        pause,
        play,
        seekToTime,
        setMutedState,
        setVolumeState,
        setPlaybackRate,
        mediaElementSourceRef,
        setMediaElementSource,
      ]
    );

    const ctxValue = useMemo(
      () => ({
        play,
        pause,
        seekToTime,
        setVolume: setVolumeState,
        volume: effectiveVolumeState,
        ready,
        setMuted: setMutedState,
        muted: effectiveMutedState,
        playbackState: publicPlaybackState,
        currentTime,
        duration,
        autoPlay,
        controls,
        loop,
        preload,
        playbackRate: effectivePlaybackRate,
        preservesPitch,
        sourcePath: path,
        source,
      }),
      [
        play,
        pause,
        seekToTime,
        setVolumeState,
        effectiveVolumeState,
        ready,
        setMutedState,
        effectiveMutedState,
        publicPlaybackState,
        currentTime,
        duration,
        autoPlay,
        controls,
        loop,
        preload,
        effectivePlaybackRate,
        preservesPitch,
        path,
        source,
      ]
    );

    return (
      <AudioComponentContext.Provider value={ctxValue}>
        <View style={{ alignSelf: 'stretch', width: '100%' }}>
          {controls && <AudioControls />}
          {children}
        </View>
      </AudioComponentContext.Provider>
    );
  })
);

export default Audio;
