import { useCallback, useEffect, useRef, useState } from 'react';
import type { AudioBufferSourceNode } from 'nitro-audio-api';
import { AudioManager } from 'nitro-audio-api';
import { Text, View } from 'nitro-ui-renderer';

import { ListSection, RoundButton } from '../../components';
import { audioContext } from '../../singletons';
import { colors } from '../../styles';
import { formatClock } from '../../utils/formatClock';
import { type Recording, useRecordings } from './recordingsStore';

const rowPadding = 14;
const playButtonSize = 32;
const previewHeight = 22;

function dayLabel(date: Date) {
  const startOfDay = (day: Date) =>
    new Date(day.getFullYear(), day.getMonth(), day.getDate()).getTime();
  const daysAgo = Math.round(
    (startOfDay(new Date()) - startOfDay(date)) / 86_400_000
  );
  if (daysAgo === 0) {
    return 'Today';
  }
  if (daysAgo === 1) {
    return 'Yesterday';
  }
  return date.toLocaleDateString(undefined, { month: 'short', day: 'numeric' });
}

function Preview({ levels }: { levels: number[] }) {
  return (
    <View
      layout={{
        height: previewHeight,
        flexDirection: 'row',
        alignItems: 'center',
        gap: 1.2,
      }}
    >
      {levels.map((level, index) => (
        <View
          key={index}
          layout={{ width: 2.2, height: Math.max(2.2, level * previewHeight) }}
          style={{ cornerRadius: 1.1, background: colors.textMuted }}
        />
      ))}
    </View>
  );
}

interface RecordingRowProps {
  recording: Recording;
  isPlaying: boolean;
  onTogglePlay: (recording: Recording) => void;
}

function RecordingRow({
  recording,
  isPlaying,
  onTogglePlay,
}: RecordingRowProps) {
  return (
    <View
      layout={{
        flexDirection: 'row',
        alignItems: 'center',
        gap: 12,
        paddingVertical: 10,
        paddingLeft: rowPadding,
        paddingRight: 12,
      }}
    >
      <View layout={{ flex: 1 }}>
        <Text fontSize={17} color={colors.textPrimary} numberOfLines={1}>
          {recording.title}
        </Text>
        <Text fontSize={13} color={colors.textMuted} layout={{ marginTop: 2 }}>
          {`${dayLabel(recording.createdAt)} · ${formatClock(recording.duration)}`}
        </Text>
      </View>
      <Preview levels={recording.preview} />
      <RoundButton
        variant="glass"
        icon={isPlaying ? 'pause' : 'play'}
        onPress={() => onTogglePlay(recording)}
        size={playButtonSize}
        iconSize={15}
        iconColor={colors.textPrimary}
      />
    </View>
  );
}

interface RecordingsListProps {
  /** Stops playback and blocks it, e.g. while a new take is recorded. */
  disabled: boolean;
}

/** The takes recorded this session, newest first, each playable in place. */
function RecordingsList({ disabled }: RecordingsListProps) {
  const recordings = useRecordings();
  const [playingId, setPlayingId] = useState<number | null>(null);
  const sourceRef = useRef<AudioBufferSourceNode | null>(null);
  // Bumped by every stop, so a play still awaiting the session sees it lost.
  const playGenerationRef = useRef(0);

  const stop = useCallback(() => {
    playGenerationRef.current += 1;
    try {
      // A source that already ended may throw; there is nothing left to stop.
      sourceRef.current?.stop();
    } catch {}
    sourceRef.current?.disconnect();
    sourceRef.current = null;
    setPlayingId(null);
  }, []);

  const onTogglePlay = useCallback(
    async (recording: Recording) => {
      const wasPlaying = playingId === recording.id;
      stop();
      if (wasPlaying || disabled) {
        return;
      }

      const generation = playGenerationRef.current;
      await AudioManager.setAudioSessionActivity(true);
      if (generation !== playGenerationRef.current) {
        return;
      }

      const source = audioContext.createBufferSource();
      source.buffer = recording.buffer;
      source.connect(audioContext.destination);
      source.onended = () => {
        if (sourceRef.current === source) {
          stop();
        }
      };
      source.start(audioContext.currentTime);
      // The source must stay referenced until it ends, or it can be collected
      // mid-playback.
      sourceRef.current = source;
      setPlayingId(recording.id);
    },
    [disabled, playingId, stop]
  );

  useEffect(() => {
    if (disabled) {
      stop();
    }
  }, [disabled, stop]);

  useEffect(() => stop, [stop]);

  if (recordings.length === 0) {
    return (
      // The padding keeps it clear of the top where the content can't grow.
      <View
        layout={{
          flex: 1,
          paddingVertical: 48,
          alignItems: 'center',
          justifyContent: 'center',
          gap: 4,
        }}
      >
        <Text fontSize={17} fontWeight="semibold" color={colors.textSecondary}>
          No recordings
        </Text>
        <Text fontSize={15} color={colors.textMuted}>
          Takes you record appear here.
        </Text>
      </View>
    );
  }

  return (
    <ListSection title="Recordings" separatorInset={rowPadding}>
      {recordings.map((recording) => (
        <RecordingRow
          key={recording.id}
          recording={recording}
          isPlaying={playingId === recording.id}
          onTogglePlay={onTogglePlay}
        />
      ))}
    </ListSection>
  );
}

export default RecordingsList;
