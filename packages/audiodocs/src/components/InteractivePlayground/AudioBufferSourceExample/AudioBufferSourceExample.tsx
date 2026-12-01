import React, { useEffect, useRef, useState, useCallback, FC } from 'react';
import {
  AudioContext,
  AudioBufferSourceNode,
  AudioBuffer,
  AnalyserNode,
} from 'react-native-audio-api';
import styles from '../styles.module.css';
import { WaveformVisualizer } from '../WaveformVisualizer';

const FFT_SIZE = 2048;

interface AudioBufferSourceExampleProps {
  playbackRate: number;
  detune: number;
  loop: boolean;
  loopStart: number;
  loopEnd: number;
  pitchCorrection: boolean;
  onBufferLoad: (duration: number) => void;
  theme: 'light' | 'dark';
}

const AudioBufferSourceExample: FC<AudioBufferSourceExampleProps> = (props) => {
  const {
    playbackRate,
    detune,
    loop,
    loopStart,
    loopEnd,
    pitchCorrection,
    onBufferLoad,
    theme,
  } = props;

  const [isPlaying, setIsPlaying] = useState(false);
  const [audioLoaded, setAudioLoaded] = useState(false);
  const [visualizedAnalyser, setVisualizedAnalyser] =
    useState<AnalyserNode | null>(null);

  const audioContextRef = useRef<AudioContext | null>(null);
  const bufferSourceRef = useRef<AudioBufferSourceNode | null>(null);
  const audioBufferRef = useRef<AudioBuffer | null>(null);
  const analyserRef = useRef<AnalyserNode | null>(null);

  const stopSource = useCallback(() => {
    if (bufferSourceRef.current) {
      bufferSourceRef.current.onended = null; // Prevent onended from firing on manual stop
      bufferSourceRef.current.stop();
      bufferSourceRef.current = null;
    }
  }, []);

  const startSource = useCallback(
    (ctx: AudioContext, buffer: AudioBuffer) => {
      const source = ctx.createBufferSource({
        pitchCorrection,
      });

      source.buffer = buffer;
      source.playbackRate.value = playbackRate;
      source.detune.value = detune;
      source.loop = loop;
      source.loopStart = loopStart;
      source.loopEnd = loopEnd;

      source.connect(analyserRef.current!);
      source.start();
      bufferSourceRef.current = source;

      source.onended = () => {
        if (source === bufferSourceRef.current) {
          bufferSourceRef.current = null;
          setIsPlaying(false);
        }
      };
    },
    [playbackRate, detune, loop, loopStart, loopEnd, pitchCorrection]
  );

  const stopSound = useCallback(() => {
    stopSource();
    setIsPlaying(false);
  }, [stopSource]);

  const playSound = useCallback(async () => {
    const ctx = audioContextRef.current;
    const buffer = audioBufferRef.current;
    if (!ctx || !buffer) {
      return;
    }

    stopSource();
    await ctx.resume();
    startSource(ctx, buffer);
    setIsPlaying(true);
  }, [startSource, stopSource]);

  const handlePlayButtonClick = () => {
    if (isPlaying) {
      stopSound();
    } else {
      playSound();
    }
  };

  useEffect(() => {
    let mounted = true;
    const init = async () => {
      const ctx = new AudioContext();
      audioContextRef.current = ctx;

      const analyser = ctx.createAnalyser();
      analyser.fftSize = FFT_SIZE;
      analyserRef.current = analyser;
      analyser.connect(ctx.destination);

      try {
        const response = await fetch(
          '/react-native-audio-api/audio/music/example-music-01.mp3'
        );
        const arrayBuffer = await response.arrayBuffer();
        const decoded = await ctx.decodeAudioData(arrayBuffer);
        if (!mounted) {
          return;
        }
        audioBufferRef.current = decoded;
        setVisualizedAnalyser(analyser);
        setAudioLoaded(true);
        onBufferLoad(decoded.duration);
      } catch (err) {
        console.warn('Error loading audio buffer:', err);
      }
    };

    init();
    return () => {
      mounted = false;
      audioContextRef.current?.close();
    };
  }, [onBufferLoad]);

  // pitchCorrection is fixed when a source is created, so a playing source is
  // replaced by one built with the new value.
  const appliedPitchCorrectionRef = useRef(pitchCorrection);
  useEffect(() => {
    if (appliedPitchCorrectionRef.current === pitchCorrection) {
      return;
    }
    appliedPitchCorrectionRef.current = pitchCorrection;

    const ctx = audioContextRef.current;
    const buffer = audioBufferRef.current;
    if (bufferSourceRef.current && ctx && buffer) {
      stopSource();
      startSource(ctx, buffer);
    }
  }, [pitchCorrection, startSource, stopSource]);

  useEffect(() => {
    const source = bufferSourceRef.current;
    const ctx = audioContextRef.current;
    if (!source || !ctx) {
      return;
    }

    const RAMP_TIME = 0.05;

    source.playbackRate.setValueAtTime(
      playbackRate,
      ctx.currentTime + RAMP_TIME
    );
    source.detune.setValueAtTime(detune, ctx.currentTime + RAMP_TIME);

    source.loop = loop;
    source.loopStart = loopStart;
    source.loopEnd = loopEnd;
  }, [playbackRate, detune, loop, loopStart, loopEnd]);

  return (
    <div className={styles.playerContainer}>
      <WaveformVisualizer
        analyserNode={visualizedAnalyser}
        fftSize={FFT_SIZE}
        theme={theme}
      />

      <button
        onClick={handlePlayButtonClick}
        className={`${styles.playButton} ${isPlaying ? styles.playing : ''}`}
        disabled={!audioLoaded}
      >
        {audioLoaded ? (isPlaying ? 'Stop' : 'Play') : '...'}
      </button>
    </div>
  );
};

export default AudioBufferSourceExample;
