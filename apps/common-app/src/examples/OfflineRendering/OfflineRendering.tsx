import React, { FC, useEffect, useRef, useState } from 'react';
import { ScrollView, StyleSheet, Text } from 'react-native';
import {
  AudioBufferSourceNode,
  EncodedFileInfo,
  FileFormat,
  FilePreset,
  OfflineAudioContext,
  decodeAudioData,
  encodeAudioData,
} from 'react-native-audio-api';

import {
  Button,
  Card,
  Container,
  LabeledRow,
  Select,
  Slider,
} from '../../components';
import { colors, typography } from '../../styles';
import { useAudioContext } from '../../utils/audio';
import { createMoodChain, moodOrder, moods } from '../../utils/moodFilters';
import type { Mood } from '../../utils/moodFilters';
import { sampleTrackNames, sampleTracks } from '../../utils/sampleTracks';
import type { SampleTrackName } from '../../utils/sampleTracks';

/** The Player demo's moods, by label. */
const moodByLabel = Object.fromEntries(
  moodOrder.map((mood) => [moods[mood].label, mood])
) as Record<string, Mood>;
const moodLabels = Object.keys(moodByLabel);

const FORMATS = {
  'M4A': FileFormat.M4A,
  'WAV': FileFormat.Wav,
  'FLAC': FileFormat.Flac,
  'Opus (Ogg)': FileFormat.OpusOgg,
};
type FormatName = keyof typeof FORMATS;

type QualityName = keyof typeof FilePreset;

type PlayState = 'stopped' | 'starting' | 'playing' | 'paused';

const OfflineRendering: FC = () => {
  const audioContext = useAudioContext();
  const [source, setSource] = useState<SampleTrackName>('Music sample');
  const [moodLabel, setMoodLabel] = useState(moods.radio.label);
  const [volume, setVolume] = useState(1);
  const [format, setFormat] = useState<FormatName>('M4A');
  const [quality, setQuality] = useState<QualityName>('High');
  const [isProcessing, setIsProcessing] = useState(false);
  const [result, setResult] = useState<EncodedFileInfo | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [playState, setPlayState] = useState<PlayState>('stopped');
  const playerRef = useRef<AudioBufferSourceNode | null>(null);
  // Set synchronously while Play decodes, so a second press can't start a second source;
  // stopPlayback() clears it, so a decode it overtook starts nothing.
  const pendingPlayRef = useRef<object | null>(null);

  const stopPlayback = () => {
    pendingPlayRef.current = null;
    const player = playerRef.current;
    playerRef.current = null;
    if (player) {
      player.onended = null;
      player.stop();
      player.disconnect();
    }
    setPlayState('stopped');
  };

  useEffect(() => stopPlayback, []);

  const renderAndEncode = async () => {
    stopPlayback();
    setIsProcessing(true);
    setResult(null);
    setError(null);

    try {
      const input = await decodeAudioData(sampleTracks[source]);
      const offlineContext = new OfflineAudioContext(
        input.numberOfChannels,
        input.length,
        input.sampleRate
      );

      const moodChain = createMoodChain(offlineContext);
      moodChain.apply(moodByLabel[moodLabel], { immediate: true });
      const gain = offlineContext.createGain();
      gain.gain.value = volume;
      gain.connect(moodChain.input);

      const player = offlineContext.createBufferSource();
      player.buffer = input;
      player.connect(gain);
      player.start();

      const rendered = await offlineContext.startRendering();
      setResult(
        await encodeAudioData(rendered, {
          format: FORMATS[format],
          preset: FilePreset[quality],
        })
      );
    } catch (e) {
      setError(e instanceof Error ? e.message : String(e));
    } finally {
      setIsProcessing(false);
    }
  };

  // The written file is decoded rather than the rendered buffer replayed, so
  // what you hear is what the encoder produced.
  const startPlayback = async (path: string) => {
    if (pendingPlayRef.current) {
      return;
    }
    const request = {};
    pendingPlayRef.current = request;
    setPlayState('starting');
    try {
      const buffer = await audioContext.decodeAudioData(path);
      if (pendingPlayRef.current !== request) {
        return;
      }
      const player = audioContext.createBufferSource();
      player.buffer = buffer;
      player.connect(audioContext.destination);
      player.onended = () => {
        player.disconnect();
        if (playerRef.current === player) {
          playerRef.current = null;
          setPlayState('stopped');
        }
      };
      playerRef.current = player;
      player.start();
      await audioContext.resume();
      setPlayState('playing');
    } catch (e) {
      if (pendingPlayRef.current === request) {
        stopPlayback();
      }
      setError(e instanceof Error ? e.message : String(e));
    } finally {
      if (pendingPlayRef.current === request) {
        pendingPlayRef.current = null;
      }
    }
  };

  // Pausing suspends this screen's context, which holds only this one source.
  const togglePlayback = async () => {
    if (playState === 'stopped') {
      if (result) {
        await startPlayback(result.path);
      }
      return;
    }
    try {
      if (playState === 'playing') {
        await audioContext.suspend();
        setPlayState('paused');
      } else if (playState === 'paused') {
        await audioContext.resume();
        setPlayState('playing');
      }
    } catch (e) {
      setError(e instanceof Error ? e.message : String(e));
    }
  };

  return (
    <Container>
      <ScrollView
        contentContainerStyle={styles.content}
        showsVerticalScrollIndicator={false}
      >
        <LabeledRow label="Source">
          <Select
            value={source}
            options={sampleTrackNames}
            onChange={setSource}
          />
        </LabeledRow>
        <LabeledRow label="Mood">
          <Select
            value={moodLabel}
            options={moodLabels}
            onChange={setMoodLabel}
          />
        </LabeledRow>
        <Slider
          label="Volume"
          min={0}
          max={2}
          step={0.05}
          value={volume}
          onValueChange={setVolume}
        />
        <LabeledRow label="Format">
          <Select
            value={format}
            options={Object.keys(FORMATS) as FormatName[]}
            onChange={setFormat}
          />
        </LabeledRow>
        <LabeledRow label="Quality">
          <Select
            value={quality}
            options={Object.keys(FilePreset) as QualityName[]}
            onChange={setQuality}
          />
        </LabeledRow>
        <Button
          title={isProcessing ? 'Processing…' : 'Render & encode'}
          onPress={renderAndEncode}
          disabled={isProcessing}
        />
        {result && (
          <Card>
            <Text style={typography.sectionTitle}>Encoded file</Text>
            <Text style={styles.detail} selectable>
              {result.path}
            </Text>
            <Text style={styles.detail}>
              {result.size.toFixed(2)} MB · {result.duration.toFixed(2)} s
            </Text>
            <Button
              title={playState === 'playing' ? 'Pause' : 'Play'}
              onPress={togglePlayback}
              disabled={playState === 'starting'}
            />
          </Card>
        )}
        {error && <Text style={styles.error}>{error}</Text>}
      </ScrollView>
    </Container>
  );
};

export default OfflineRendering;

const styles = StyleSheet.create({
  content: {
    gap: 20,
    paddingBottom: 24,
  },
  detail: {
    color: colors.textSecondary,
    fontSize: 13,
  },
  error: {
    color: colors.danger,
    textAlign: 'center',
  },
});
