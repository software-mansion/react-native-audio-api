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
import { useStableAudioProps, resolveSourcePath } from './utils';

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
    const [volume, setVolume] = useState(1);
    const [isMuted, setMuted] = useState(muted);
    const [playbackRate, setPlaybackRateState] = useState(1);
    const [preservesPitch, setPreservesPitch] = useState(true);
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
    const lastVolumeChangeRef = useRef({ volume, muted: isMuted });

    const path = useMemo(() => {
      if (typeof source === 'number') {
        throw new Error('Asset source is not supported on web');
      }
      return resolveSourcePath(source);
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
      el.playbackRate = playbackRate;
    }, [playbackRate]);

    useEffect(() => {
      const el = audioRef.current;
      if (!el) {
        return;
      }
      el.volume = volume;
    }, [volume]);

    useEffect(() => {
      const el = audioRef.current;
      if (!el) {
        return;
      }
      el.muted = isMuted;
    }, [isMuted]);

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
        setMuted(el.muted);
        setVolume(el.volume);

        const last = lastVolumeChangeRef.current;
        if (last.volume !== el.volume || last.muted !== el.muted) {
          lastVolumeChangeRef.current = { volume: el.volume, muted: el.muted };
          onVolumeChange(el.volume, el.muted);
        }
      };

      el.addEventListener('timeupdate', handleTimeUpdate);
      el.addEventListener('volumechange', handleVolumeChange);
      // NaN before metadata loads, Infinity for a live stream; the context
      // reports an unknown duration as 0.
      setDuration(Number.isFinite(el.duration) ? el.duration : 0);
      setCurrentTime(el.currentTime);
      lastVolumeChangeRef.current = { volume: el.volume, muted: el.muted };

      return () => {
        el.removeEventListener('timeupdate', handleTimeUpdate);
        el.removeEventListener('volumechange', handleVolumeChange);
      };
    }, [onPositionChange, onVolumeChange, ready]);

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

    const setPlaybackRate = useCallback((nextPlaybackRate: number) => {
      // Written to the element here as well, so that a rate the browser
      // rejects throws to the caller and not from an effect.
      if (audioRef.current) {
        audioRef.current.playbackRate = nextPlaybackRate;
      }
      setPlaybackRateState(nextPlaybackRate);
    }, []);

    useImperativeHandle(
      ref,
      () => ({
        play,
        pause,
        seekToTime,
        setVolume,
        setMuted,
        setPlaybackRate,
        setPreservesPitch,
      }),
      [pause, play, seekToTime, setPlaybackRate]
    );

    const ctxValue = useMemo(
      () => ({
        play,
        pause,
        seekToTime,
        setVolume,
        ready,
        volume,
        setMuted,
        muted: isMuted,
        playbackState: publicPlaybackState,
        duration,
        autoPlay,
        loop,
        preload,
        playbackRate,
        preservesPitch,
      }),
      [
        play,
        pause,
        seekToTime,
        ready,
        volume,
        isMuted,
        publicPlaybackState,
        duration,
        autoPlay,
        loop,
        preload,
        playbackRate,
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
              muted={isMuted}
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
