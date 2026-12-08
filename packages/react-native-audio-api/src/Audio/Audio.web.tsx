import React, {
  useCallback,
  useEffect,
  useImperativeHandle,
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
import { useStableAudioProps, usePropWithOverride } from './utils';

const Audio = React.memo(
  React.forwardRef<AudioTagHandle, AudioProps>((props, ref) => {
    const { children } = props;
    const {
      autoPlay,
      controls,
      loop,
      muted,
      preload,
      source,
      playbackRate,
      preservesPitch,
      volume,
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

    const audioRef = useRef<HTMLAudioElement>(null);
    const [effectiveVolumeState, setVolumeState] = usePropWithOverride(volume);
    const [effectiveMutedState, setMutedState] = usePropWithOverride(muted);
    const [effectivePlaybackRate, setPlaybackRateState] =
      usePropWithOverride(playbackRate);
    const [ready, setReady] = useState(false);
    const [playbackState, setPlaybackState] =
      useState<AudioTagPlaybackState>('idle');
    const [isBuffering, setIsBuffering] = useState(false);
    const [currentTime, setCurrentTime] = useState(0);
    const [duration, setDuration] = useState(0);

    // See the native Audio.tsx's identical comment: kept derived rather than
    // folded into playbackState so a stall starting/ending doesn't have to
    // tear down whatever effect is watching playbackState.
    const publicPlaybackState = useMemo<AudioTagPlaybackState>(
      () =>
        playbackState === 'playing' && isBuffering
          ? 'buffering'
          : playbackState,
      [playbackState, isBuffering]
    );
    const lastElementVolumeRef = useRef(muted ? 0 : volume);

    const reportedVolumeState = useMemo(() => {
      return effectiveMutedState ? 0 : effectiveVolumeState;
    }, [effectiveMutedState, effectiveVolumeState]);

    const path = useMemo(() => {
      if (!source) {
        return '';
      }
      if (typeof source === 'string') {
        return source;
      }
      if (typeof source === 'number') {
        throw new Error('Asset source is not supported on web');
      }
      return source.uri ?? '';
    }, [source]);

    useEffect(() => {
      const el = audioRef.current;
      if (!el) {
        return;
      }
      el.loop = loop;
      // `preservesPitch` is non-standard but supported in modern browsers.
      (el as HTMLAudioElement & { preservesPitch?: boolean }).preservesPitch =
        preservesPitch;
    }, [loop, preservesPitch]);

    useEffect(() => {
      const el = audioRef.current;
      if (!el) {
        return;
      }
      el.playbackRate = effectivePlaybackRate;
    }, [effectivePlaybackRate]);

    useEffect(() => {
      const el = audioRef.current;
      if (!el) {
        return;
      }
      el.volume = effectiveVolumeState;
    }, [effectiveVolumeState]);

    useEffect(() => {
      const el = audioRef.current;
      if (!el) {
        return;
      }
      el.muted = effectiveMutedState;
    }, [effectiveMutedState]);

    useEffect(() => {
      const el = audioRef.current;
      if (!el) {
        return;
      }

      const handleTimeUpdate = () => {
        setCurrentTime(el.currentTime);
        onPositionChange(el.currentTime);
      };

      const handleVolumeChange = () => {
        const nextMuted = el.muted;
        const nextVolume = nextMuted ? 0 : el.volume;

        setMutedState(nextMuted);
        setVolumeState(el.volume);

        if (lastElementVolumeRef.current !== nextVolume) {
          lastElementVolumeRef.current = nextVolume;
          onVolumeChange(nextVolume);
        }
      };

      el.addEventListener('timeupdate', handleTimeUpdate);
      el.addEventListener('volumechange', handleVolumeChange);
      // NaN before metadata loads, Infinity for a live stream; the context
      // reports an unknown duration as 0.
      setDuration(Number.isFinite(el.duration) ? el.duration : 0);
      setCurrentTime(el.currentTime);
      lastElementVolumeRef.current = el.muted ? 0 : el.volume;

      return () => {
        el.removeEventListener('timeupdate', handleTimeUpdate);
        el.removeEventListener('volumechange', handleVolumeChange);
      };
    }, [
      onPositionChange,
      onVolumeChange,
      ready,
      setMutedState,
      setVolumeState,
    ]);

    // play() and pause() only drive the element: its `play` and `pause`
    // events update the state and call the handlers, so a call made here
    // reports exactly once, like a press on the browser's own controls.
    const play = useCallback(() => {
      audioRef.current?.play().catch((error: Error) => {
        // A pause() that arrives before playback starts rejects the pending
        // play() with AbortError, which is not a failure.
        if (error.name !== 'AbortError') {
          onError(error);
        }
      });
    }, [onError]);

    const pause = useCallback(() => {
      audioRef.current?.pause();
    }, []);

    const seekToTime = useCallback(
      (seconds: number) => {
        const el = audioRef.current;
        if (!el) {
          return;
        }
        const nextTime =
          duration > 0
            ? Math.max(0, Math.min(seconds, duration))
            : Math.max(0, seconds);
        el.currentTime = nextTime;
        setCurrentTime(nextTime);
      },
      [duration]
    );

    const setVolume = setVolumeState;
    const setMuted = setMutedState;

    const setPlaybackRate = useCallback(
      (nextPlaybackRate: number) => {
        // Written to the element here as well, so that a rate the browser
        // rejects throws to the caller and not from an effect.
        if (audioRef.current) {
          audioRef.current.playbackRate = nextPlaybackRate;
        }
        setPlaybackRateState(nextPlaybackRate);
      },
      [setPlaybackRateState]
    );

    useImperativeHandle(
      ref,
      () => ({
        play,
        pause,
        seekToTime,
        setVolume,
        setMuted,
        setPlaybackRate,
      }),
      [pause, play, seekToTime, setMuted, setVolume, setPlaybackRate]
    );

    const ctxValue = useMemo(
      () => ({
        play,
        pause,
        seekToTime,
        setVolume,
        ready,
        volume: reportedVolumeState,
        setMuted,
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
        setVolume,
        ready,
        reportedVolumeState,
        setMuted,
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
            <audio
              autoPlay={autoPlay}
              controls={controls}
              loop={loop}
              muted={effectiveMutedState}
              preload={preload}
              src={path}
              ref={audioRef}
              onLoadStart={() => {
                setReady(false);
                onLoadStart();
              }}
              onLoadedData={() => {
                setReady(true);
                onLoad();
              }}
              onPlay={() => {
                setPlaybackState('playing');
                onPlay();
              }}
              onPause={() => {
                setPlaybackState((state) =>
                  state === 'playing' ? 'paused' : state
                );
                setIsBuffering(false);
                onPause();
              }}
              onEnded={() => {
                setPlaybackState('idle');
                setCurrentTime(duration);
                setIsBuffering(false);
                onEndedCallback();
              }}
              onError={() => {
                setReady(false);
                onError(new Error('Failed to load audio element source'));
              }}
              onWaiting={() => {
                setIsBuffering(true);
                onWaiting();
              }}
              onPlaying={() => {
                setIsBuffering(false);
                onPlaying();
              }}
            />
            {children}
          </View>
        </AudioProgressContext.Provider>
      </AudioComponentContext.Provider>
    );
  })
);

export default Audio;
