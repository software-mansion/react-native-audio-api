import React, { FC, useCallback, useEffect, useRef, useState } from 'react';
import {
  AnalyserNode,
  AudioContext,
  GainNode,
  OscillatorNode,
  OscillatorType,
} from 'react-native-audio-api';
import styles from '../styles.module.css';
import { WaveformVisualizer } from '../WaveformVisualizer';

const FFT_SIZE = 2048;

interface OscillatorExampleProps {
  type: OscillatorType;
  frequency: number;
  detune: number;
  volume: number;
  theme: 'light' | 'dark';
}

const OscillatorExample: FC<OscillatorExampleProps> = ({
  type,
  frequency,
  detune,
  volume,
  theme,
}) => {
  const [isPlaying, setIsPlaying] = useState(false);

  const audioContextRef = useRef<AudioContext | null>(null);
  const oscillatorRef = useRef<OscillatorNode | null>(null);
  const gainRef = useRef<GainNode | null>(null);
  const [analyser, setAnalyser] = useState<AnalyserNode | null>(null);

  // Created on the first Play, so the page opens no AudioContext until then.
  const ensureAudioGraph = useCallback(() => {
    if (audioContextRef.current) {
      return audioContextRef.current;
    }

    const ctx = new AudioContext();
    const g = ctx.createGain();
    const analyserNode = ctx.createAnalyser();
    analyserNode.fftSize = FFT_SIZE;

    g.connect(analyserNode);
    analyserNode.connect(ctx.destination);

    audioContextRef.current = ctx;
    gainRef.current = g;
    setAnalyser(analyserNode);
    return ctx;
  }, []);

  const stopSound = useCallback(() => {
    if (oscillatorRef.current) {
      oscillatorRef.current.stop();
      oscillatorRef.current = null;
    }
    setIsPlaying(false);
  }, []);

  const playSound = useCallback(() => {
    if (isPlaying) {
      stopSound();
      return;
    }

    const ctx = ensureAudioGraph();
    const osc = ctx.createOscillator();

    osc.type = type;

    osc.frequency.value = frequency;
    osc.detune.value = detune;

    const safeVolume =
      type === 'square' || type === 'sawtooth' ? volume * 0.3 : volume;
    if (gainRef.current) gainRef.current.gain.value = safeVolume;

    osc.connect(gainRef.current!);

    osc.start();

    osc.onended = () => {
      if (osc === oscillatorRef.current) {
        setIsPlaying(false);
      }
    };

    oscillatorRef.current = osc;
    setIsPlaying(true);
  }, [type, frequency, detune, volume, isPlaying, stopSound, ensureAudioGraph]);

  useEffect(
    () => () => {
      audioContextRef.current?.close();
      audioContextRef.current = null;
      oscillatorRef.current = null;
    },
    []
  );

  useEffect(() => {
    const osc = oscillatorRef.current;
    const g = gainRef.current;
    if (osc && g) {
      osc.frequency.value = frequency;
      osc.detune.value = detune;
      osc.type = type;
      const safeVolume =
        type === 'square' || type === 'sawtooth' ? volume * 0.3 : volume;
      g.gain.value = safeVolume;
    }
  }, [frequency, detune, volume, type]);

  return (
    <div className={styles.oscillatorContainer}>
      <WaveformVisualizer
        analyserNode={analyser}
        fftSize={FFT_SIZE}
        theme={theme}
      />

      <button
        onClick={() => (isPlaying ? stopSound() : playSound())}
        className={`${styles.playButton} ${isPlaying ? styles.playing : ''}`}
      >
        {isPlaying ? 'Stop' : 'Play'}
      </button>
    </div>
  );
};

export default OscillatorExample;
