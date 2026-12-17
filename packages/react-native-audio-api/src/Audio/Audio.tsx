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

import { AudioComponentContext, AudioProgressContext } from './AudioTagContext';
import {
  useStableAudioProps,
  resolveSourcePath,
  usePropWithOverride,
} from './utils';
import AudioControls from './controls/AudioControls';
import { useAudioSourceLoader } from './useAudioSourceLoader';
import { assertValidPlaybackRate } from './StreamSourceNode';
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
     * Position in seconds requested by seekToTime() while no source was loaded,
     * applied when playback starts. `null` when there is none.
     */
    const seekAwaitingSourceRef = useRef<number | null>(null);

    const handleSourceReplaced = useCallback(() => {
      seekAwaitingSourceRef.current = null;
      setPlaybackState('idle');
      setCurrentTime(0);
    }, []);

    const {
      streamSourceRef,
      streamSource,
      mediaElementSourceRef,
      setMediaElementSource,
      ready,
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
      onSourceReplaced: handleSourceReplaced,
    });

    useLayoutEffect(() => {
      streamSourceRef.current?.setVolume(effectiveVolumeState);
    }, [effectiveVolumeState, streamSourceRef]);

    /**
     * True while a play() call waits for the source to load. pause() clears it,
     * and so does the first play() to start the source, so the load finishing
     * neither overrides a pause nor starts playback twice.
     */
    const isPlayPendingRef = useRef(false);

    const play = useCallback(async () => {
      if (!streamSourceRef.current) {
        isPlayPendingRef.current = true;
        const loaded = await loadForPlayback();
        if (!loaded || !isPlayPendingRef.current) {
          return;
        }
      }

      if (!streamSourceRef.current) {
        return;
      }

      isPlayPendingRef.current = false;
      const seekAwaitingSource = seekAwaitingSourceRef.current;
      if (seekAwaitingSource != null) {
        seekAwaitingSourceRef.current = null;
        streamSourceRef.current.seekToTime(
          clampToTrack(
            seekAwaitingSource,
            streamSourceRef.current.getDuration()
          )
        );
      }
      streamSourceRef.current.play();
      setPlaybackState('playing');
      onPlay();
    }, [streamSourceRef, loadForPlayback, onPlay]);

    playRef.current = () => {
      play();
    };

    const pause = useCallback(() => {
      isPlayPendingRef.current = false;
      streamSourceRef.current?.pause();
      setPlaybackState('paused');
      onPause();
    }, [onPause, streamSourceRef]);

    const setPlaybackRate = useCallback(
      (nextPlaybackRate: number) => {
        // Checked even without a source, so a rejected rate never reaches
        // the source created later.
        assertValidPlaybackRate(nextPlaybackRate);
        streamSourceRef.current?.setPlaybackRate(nextPlaybackRate);
        // Kept so the rate survives the node being replaced after `ended`.
        setPlaybackRateState(nextPlaybackRate);
      },
      [streamSourceRef, setPlaybackRateState]
    );

    const seekToTime = useCallback(
      (seconds: number) => {
        if (!Number.isFinite(seconds)) {
          throw new RangeError('seekToTime must be a finite number.');
        }

        const loadedSource = streamSourceRef.current;
        const nextTime = clampToTrack(
          seconds,
          loadedSource?.getDuration() ?? duration
        );
        if (loadedSource) {
          seekAwaitingSourceRef.current = null;
          loadedSource.seekToTime(nextTime);
        } else {
          seekAwaitingSourceRef.current = nextTime;
        }
        setCurrentTime(nextTime);
        onPositionChange(nextTime);
      },
      [duration, setCurrentTime, onPositionChange, streamSourceRef]
    );

    useEffect(() => {
      if (lastEffectiveVolumeRef.current !== effectiveVolumeState) {
        lastEffectiveVolumeRef.current = effectiveVolumeState;
        onVolumeChange(effectiveVolumeState);
      }
    }, [onVolumeChange, effectiveVolumeState]);

    useEffect(() => {
      streamSourceRef.current?.setLoop(loop);
    }, [loop, streamSourceRef]);

    useEffect(() => {
      streamSourceRef.current?.setPlaybackRate(effectivePlaybackRate);
    }, [effectivePlaybackRate, streamSourceRef]);

    useEffect(() => {
      streamSourceRef.current?.setPreservesPitch(preservesPitch);
    }, [preservesPitch, streamSourceRef]);

    useEffect(() => {
      if (playbackState !== 'playing') {
        return;
      }

      streamSource?.startPositionTracking((seconds) => {
        setCurrentTime(seconds);
        onPositionChange(seconds);
      });

      return () => {
        streamSource?.stopPositionTracking();
      };
    }, [onPositionChange, playbackState, streamSource]);

    useEffect(() => {
      // Clears a stall that was in progress when playback stopped or when the
      // source was replaced: neither reports its end.
      setIsBuffering(false);
      if (playbackState !== 'playing') {
        return;
      }

      streamSource?.startBufferingTracking((buffering) => {
        setIsBuffering(buffering);
        if (buffering) {
          onWaiting();
        } else {
          onPlaying();
        }
      });

      return () => {
        streamSource?.stopBufferingTracking();
      };
    }, [onWaiting, onPlaying, playbackState, streamSource]);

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
        duration,
        autoPlay,
        loop,
        preload,
        playbackRate: effectivePlaybackRate,
        preservesPitch,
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
        duration,
        autoPlay,
        loop,
        preload,
        effectivePlaybackRate,
        preservesPitch,
      ]
    );

    const progressValue = useMemo(
      () => ({ currentTime, duration }),
      [currentTime, duration]
    );

    return (
      <AudioComponentContext.Provider value={ctxValue}>
        <AudioProgressContext.Provider value={progressValue}>
          <View style={{ alignSelf: 'stretch', width: '100%' }}>
            {controls && <AudioControls />}
            {children}
          </View>
        </AudioProgressContext.Provider>
      </AudioComponentContext.Provider>
    );
  })
);

export default Audio;
