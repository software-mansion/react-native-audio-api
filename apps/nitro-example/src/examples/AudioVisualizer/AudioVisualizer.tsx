import { useEffect, useRef, useState } from 'react';
import type { FC } from 'react';
import { Text, View } from 'nitro-ui-renderer';
import type { AudioBufferSourceNode } from 'nitro-audio-api';

import {
  AppIcon,
  Container,
  ControlsSheet,
  ProgressBar,
  Spinner,
} from '../../components';
import { colors } from '../../styles';
import { Pressable } from '../../ui/Pressable';
import { useAudioContext, useDecodedAudio } from '../../utils/audio';
import { formatClock } from '../../utils/formatClock';
import FreqTimeChart from './FreqTimeChart';

const FFT_SIZE = 512;

const URL =
  'https://docs.swmansion.com/react-native-audio-api/audio/music/example-music-02.mp3';

/** How often the elapsed time and progress line refresh while playing. */
const PROGRESS_INTERVAL_MS = 250;

const ANALYSER_MIN_DB = -100;
const ANALYSER_MAX_DB = -30;

const ANALYSER_SMOOTHING = 0.2;

const PLAY_BUTTON_SIZE = 40;

const AudioVisualizer: FC = () => {
  const [isPlaying, setIsPlaying] = useState(false);

  const [startTime, setStartTime] = useState(0);
  const [offset, setOffset] = useState(0);
  /** Seconds into the track, refreshed while playing. */
  const [position, setPosition] = useState(0);
  const [sheetHeight, setSheetHeight] = useState(0);

  const audioContext = useAudioContext();
  const audioBuffer = useDecodedAudio(audioContext, URL);
  const [analyser] = useState(() => {
    const node = audioContext.createAnalyser();
    node.fftSize = FFT_SIZE;
    node.minDecibels = ANALYSER_MIN_DB;
    node.maxDecibels = ANALYSER_MAX_DB;
    node.smoothingTimeConstant = ANALYSER_SMOOTHING;
    return node;
  });
  const bufferSourceRef = useRef<AudioBufferSourceNode | null>(null);

  const handlePlayPause = async () => {
    if (isPlaying) {
      const stopTime = audioContext.currentTime;
      audioContext.suspend();
      bufferSourceRef.current?.stop(stopTime);
      bufferSourceRef.current?.disconnect();
      const pausedAt = offset + stopTime - startTime;
      setOffset(pausedAt);
      setPosition(pausedAt);
      setIsPlaying(false);
      return;
    }

    if (!audioBuffer) {
      return;
    }

    await audioContext.resume();

    bufferSourceRef.current = audioContext.createBufferSource();
    bufferSourceRef.current.buffer = audioBuffer;
    bufferSourceRef.current.connect(analyser);

    const when = audioContext.currentTime;
    setStartTime(when);
    bufferSourceRef.current.start(when, offset);
    setIsPlaying(true);
  };

  useEffect(() => {
    if (!isPlaying || !audioBuffer) {
      return;
    }

    const interval = setInterval(() => {
      const current = offset + audioContext.currentTime - startTime;

      if (current < audioBuffer.duration) {
        setPosition(current);
        return;
      }

      // The track ran out: rewind so Play starts it again from the top.
      audioContext.suspend();
      bufferSourceRef.current?.disconnect();
      setIsPlaying(false);
      setOffset(0);
      setPosition(0);
    }, PROGRESS_INTERVAL_MS);

    return () => clearInterval(interval);
  }, [audioBuffer, audioContext, isPlaying, offset, startTime]);

  useEffect(() => {
    analyser.connect(audioContext.destination);

    return () => {
      bufferSourceRef.current?.disconnect();
      analyser.disconnect();
    };
  }, [analyser, audioContext]);

  const duration = audioBuffer?.duration ?? 0;
  const progress = duration > 0 ? position / duration : 0;

  return (
    <Container disablePadding>
      <View
        layout={{
          flex: 1,
          width: '100%',
          justifyContent: 'center',
          alignItems: 'stretch',
          paddingBottom: sheetHeight,
        }}
      >
        <FreqTimeChart analyser={analyser} isAnimating={isPlaying} />
      </View>
      <ControlsSheet onCoveredHeightChange={setSheetHeight}>
        <View
          layout={{
            height: 56,
            flexDirection: 'row',
            alignItems: 'center',
            paddingHorizontal: 8,
            gap: 12,
          }}
        >
          <Pressable
            onPress={handlePlayPause}
            disabled={!audioBuffer}
            layout={{
              width: PLAY_BUTTON_SIZE,
              height: PLAY_BUTTON_SIZE,
              alignItems: 'center',
              justifyContent: 'center',
            }}
            style={{ cornerRadius: PLAY_BUTTON_SIZE / 2 }}
          >
            {!audioBuffer ? (
              <Spinner color={colors.textPrimary} />
            ) : (
              <AppIcon
                name={isPlaying ? 'pause' : 'play'}
                size={22}
                color={colors.textPrimary}
              />
            )}
          </Pressable>
          <ProgressBar progress={progress} layout={{ flex: 1 }} />
          <Text
            fontSize={13}
            color={colors.textSecondary}
            layout={{ marginRight: 10 }}
          >
            {`${formatClock(position)} / ${formatClock(duration)}`}
          </Text>
        </View>
      </ControlsSheet>
    </Container>
  );
};

export default AudioVisualizer;
