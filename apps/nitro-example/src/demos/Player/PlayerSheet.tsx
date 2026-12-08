import {
  memo,
  useCallback,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import {
  AnimationCurve,
  Image,
  Text,
  useSafeAreaInsets,
  View,
} from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { AppIcon, ProgressBar, RoundButton, Spinner } from '../../components';
import { colors, layout, typography } from '../../styles';
import { usePan, useTap } from '../../ui/gestures';
import { Pressable } from '../../ui/Pressable';
import { useWindowSize } from '../../ui/useWindowSize';
import { formatClock } from '../../utils/formatClock';
import type { Track } from '../Crossfade/tracks';
import CoverBackdrop, { type ProgressHandle } from '../Crossfade/CoverBackdrop';
import { type PlaybackPosition, usePlaybackPosition } from './playbackPosition';
import { type Mood, moodOrder, moods } from './moodFilters';
import QueueCarousel from './QueueCarousel';

/** The player's two resting places; also its expansion there, 0 or 1. */
export enum SheetState {
  Mini,
  Full,
}

export const miniPlayerHeight = 64;
const miniCoverSize = 44;
const miniPaddingHorizontal = 10;
const sideGap = 8;
const settleSeconds = 0.4;
/** A drag released this fast (pt/s) goes where it was heading. */
const flingVelocity = 600;
/** Share of the way a slower drag has to cover to change the state. */
const dragCommitShare = 0.25;
const moodMenuWidth = 260;

const fill = {
  position: 'absolute',
  left: 0,
  top: 0,
  right: 0,
  bottom: 0,
} as const;

const miniButtonLayout = {
  width: 40,
  height: 40,
  alignItems: 'center',
  justifyContent: 'center',
} as const;

const topBarButtonLayout = {
  width: 32,
  height: 32,
  alignItems: 'center',
  justifyContent: 'center',
} as const;

interface PlayerSheetProps {
  tracks: Track[];
  currentIndex: number;
  isPlaying: boolean;
  isLoading: boolean;
  /** Played share of the current track; subscribed to by the progress bars only. */
  position: PlaybackPosition;
  /** Seconds. */
  duration: number;
  state: SheetState;
  onStateChange: (state: SheetState) => void;
  onTogglePlayback: () => void;
  onNext: () => void;
  onPrevious: () => void;
  onSelectTrack: (index: number) => void;
  /** Seconds into the current track. */
  onSeek: (seconds: number) => void;
  mood: Mood;
  onMoodChange: (mood: Mood) => void;
}

const clamp01 = (value: number) => Math.min(1, Math.max(0, value));

interface TrackProgressProps {
  position: PlaybackPosition;
  /** Seconds. */
  duration: number;
  onSeek: (seconds: number) => void;
}

/** The mini player's thin progress line; the only part that ticks. */
function MiniProgress({ position }: { position: PlaybackPosition }) {
  return (
    <ProgressBar
      progress={usePlaybackPosition(position)}
      color={colors.textPrimary}
      height={2}
      layout={{ position: 'absolute', left: 14, right: 14, bottom: 0 }}
    />
  );
}

interface MoodMenuProps {
  mood: Mood;
  /** Distance from the top of the full player. */
  top: number;
  onChange: (mood: Mood) => void;
  onClose: () => void;
}

/**
 * The mood filters, as a list dropped from the mood button: NitroUI has no
 * pull-down menu. A tap anywhere else closes it.
 */
function MoodMenu({ mood, top, onChange, onClose }: MoodMenuProps) {
  const dismiss = useTap(onClose);

  return (
    <View layout={fill}>
      <View gestureRecognizers={dismiss} layout={fill} />
      <View
        layout={{
          position: 'absolute',
          top,
          right: 16,
          width: moodMenuWidth,
          overflow: 'hidden',
        }}
        style={{
          cornerRadius: 16,
          background: colors.surface,
          boxShadow: [
            { offsetX: 0, offsetY: 8, blurRadius: 24, color: '#00000059' },
          ],
        }}
      >
        <Text
          {...typography.caption}
          layout={{ paddingHorizontal: 14, paddingTop: 12, paddingBottom: 6 }}
        >
          MOOD
        </Text>
        {moodOrder.map((id) => (
          <Pressable
            key={id}
            onPress={() => {
              onChange(id);
              onClose();
            }}
            layout={{
              flexDirection: 'row',
              alignItems: 'center',
              gap: 10,
              paddingHorizontal: 14,
              paddingVertical: 9,
            }}
            style={{
              background: id === mood ? colors.surfacePressed : 'transparent',
            }}
          >
            <View layout={{ flex: 1, gap: 2 }}>
              <Text fontSize={15} color={colors.textPrimary} numberOfLines={1}>
                {moods[id].label}
              </Text>
              <Text fontSize={12} color={colors.textMuted} numberOfLines={2}>
                {moods[id].description}
              </Text>
            </View>
            {id === mood && (
              <AppIcon name="circle-check" size={18} color={colors.accent} />
            )}
          </Pressable>
        ))}
      </View>
    </View>
  );
}

/**
 * The full player's seekable progress and its times, which follow the finger
 * while seeking. Its own component, so a drag re-renders only this.
 */
function TrackProgress({ position, duration, onSeek }: TrackProgressProps) {
  const progress = usePlaybackPosition(position);
  const [scrubbed, setScrubbed] = useState<number | null>(null);
  const elapsed = (scrubbed ?? progress) * duration;

  return (
    <View>
      <ProgressBar
        progress={progress}
        color={colors.textPrimary}
        onScrub={setScrubbed}
        onSeek={(share) => onSeek(share * duration)}
      />
      <View layout={{ flexDirection: 'row', justifyContent: 'space-between' }}>
        <Text fontSize={12} color={colors.textSecondary}>
          {formatClock(elapsed)}
        </Text>
        <Text fontSize={12} color={colors.textSecondary}>
          {`−${formatClock(duration - elapsed)}`}
        </Text>
      </View>
    </View>
  );
}

/**
 * The player docked at the bottom of the screen. It floats as a mini player
 * showing the current track and expands, by tapping or dragging it up, into the
 * full player: the queue centred on the current track, progress and transport.
 * The full player is a screen-sized view that slides up over the mini player;
 * it goes back down by its chevron or by dragging its top bar. (The bar only: a
 * pan over the whole player would compete with the queue's swipe and the
 * progress bar's drag.)
 */
const PlayerSheet = memo(function PlayerSheet({
  tracks,
  currentIndex,
  isPlaying,
  isLoading,
  position,
  duration,
  state,
  onStateChange,
  onTogglePlayback,
  onNext,
  onPrevious,
  onSelectTrack,
  onSeek,
  mood,
  onMoodChange,
}: PlayerSheetProps) {
  const insets = useSafeAreaInsets();
  const { height: screenHeight } = useWindowSize();
  const track = tracks[currentIndex];
  const covers = useMemo(() => tracks.map(({ cover }) => cover), [tracks]);
  const [isMoodMenuOpen, setIsMoodMenuOpen] = useState(false);

  const mini = useRef<ViewRef>(null);
  const full = useRef<ViewRef>(null);
  const backdrop = useRef<ProgressHandle>(null);
  /** 0 at the mini player, 1 at the full player, fractional while dragging. */
  const expansion = useRef<number>(state);
  const dragOrigin = useRef(0);

  const onQueuePositionChange = useCallback(
    (queuePosition: number) => backdrop.current?.setProgress(queuePosition),
    []
  );

  /** The full player slides up from under the screen as the mini one fades. */
  const showExpansion = useCallback(
    (opened: number, views = { full: full.current, mini: mini.current }) => {
      views.full?.setTranslation(0, (1 - opened) * screenHeight, 0);
      if (views.mini) {
        views.mini.opacity = 1 - clamp01(opened * 3);
      }
    },
    [screenHeight]
  );

  const settle = useCallback(
    (next: SheetState) => {
      expansion.current = next;
      // Each view's animator moves that view alone.
      full.current
        ?.animate(settleSeconds, AnimationCurve.EaseOut, () =>
          showExpansion(next, { full: full.current, mini: null })
        )
        .startAnimation();
      mini.current
        ?.animate(settleSeconds, AnimationCurve.EaseOut, () =>
          showExpansion(next, { full: null, mini: mini.current })
        )
        .startAnimation();
    },
    [showExpansion]
  );

  // Where the state says, without a move: the first layout and a new screen size.
  useLayoutEffect(() => {
    showExpansion(expansion.current);
  }, [showExpansion]);

  useLayoutEffect(() => {
    if (expansion.current !== state) {
      settle(state);
    }
    if (state === SheetState.Mini) {
      setIsMoodMenuOpen(false);
    }
  }, [settle, state]);

  const releaseTowards = (next: SheetState) => {
    settle(next);
    if (next !== state) {
      onStateChange(next);
    }
  };

  const dragHandlers = {
    onBegin: () => {
      dragOrigin.current = expansion.current;
    },
    onChange: ({ translationY }: { translationY: number }) => {
      expansion.current = clamp01(
        dragOrigin.current - translationY / screenHeight
      );
      showExpansion(expansion.current);
    },
    onEnd: ({ velocityY }: { velocityY: number }) => {
      const travelled = expansion.current - dragOrigin.current;
      if (Math.abs(velocityY) > flingVelocity) {
        releaseTowards(velocityY < 0 ? SheetState.Full : SheetState.Mini);
      } else if (Math.abs(travelled) > dragCommitShare) {
        releaseTowards(travelled > 0 ? SheetState.Full : SheetState.Mini);
      } else {
        releaseTowards(state);
      }
    },
  };
  const dragUp = usePan(dragHandlers);
  const dragDown = usePan(dragHandlers);

  const isFull = state === SheetState.Full;
  const topBarHeight = 56;

  return (
    <>
      <View
        ref={mini}
        gestureRecognizers={dragUp}
        isUserInteractionEnabled={!isFull}
        layout={{
          position: 'absolute',
          left: sideGap,
          right: sideGap,
          bottom: insets.bottom + sideGap,
          height: miniPlayerHeight,
          flexDirection: 'row',
          alignItems: 'center',
          paddingHorizontal: miniPaddingHorizontal,
          gap: 4,
        }}
        style={{
          cornerRadius: layout.cardRadius,
          cornerCurve: 'continuous',
          background: colors.surface,
          boxShadow: [
            { offsetX: 0, offsetY: 8, blurRadius: 24, color: '#00000059' },
          ],
        }}
      >
        <Pressable
          onPress={() => onStateChange(SheetState.Full)}
          layout={{
            flex: 1,
            flexDirection: 'row',
            alignItems: 'center',
            gap: 10,
          }}
        >
          <Image
            image={track.cover}
            resizeMode="cover"
            layout={{ width: miniCoverSize, height: miniCoverSize }}
            style={{ cornerRadius: 8 }}
          />
          <View layout={{ flex: 1 }}>
            <Text
              fontSize={15}
              fontWeight="semibold"
              color={colors.textPrimary}
              numberOfLines={1}
            >
              {track.title}
            </Text>
            <Text fontSize={13} color={colors.textSecondary} numberOfLines={1}>
              {track.artist}
            </Text>
          </View>
        </Pressable>
        <Pressable onPress={onTogglePlayback} layout={miniButtonLayout}>
          {isLoading ? (
            <Spinner color={colors.textPrimary} />
          ) : (
            <AppIcon
              name={isPlaying ? 'pause' : 'play'}
              size={24}
              color={colors.textPrimary}
            />
          )}
        </Pressable>
        <Pressable onPress={onNext} layout={miniButtonLayout}>
          <AppIcon name="skip-forward" size={24} color={colors.textPrimary} />
        </Pressable>
        <MiniProgress position={position} />
      </View>

      <View
        ref={full}
        isUserInteractionEnabled={isFull}
        layout={{
          ...fill,
          paddingTop: insets.top,
          paddingBottom: insets.bottom + 24,
          paddingHorizontal: 24,
        }}
        style={{ background: colors.background }}
      >
        {/* Every cover is laid out once and they blend with the queue's position. */}
        <CoverBackdrop
          ref={backdrop}
          covers={covers}
          initialProgress={currentIndex}
        />

        <View
          gestureRecognizers={dragDown}
          layout={{
            height: topBarHeight,
            flexDirection: 'row',
            alignItems: 'center',
            justifyContent: 'space-between',
          }}
        >
          <Pressable
            onPress={() => onStateChange(SheetState.Mini)}
            layout={topBarButtonLayout}
            style={{ rotate: 90 }}
          >
            <AppIcon
              name="chevron-right"
              size={26}
              color={colors.textPrimary}
            />
          </Pressable>
          <Text {...typography.caption}>
            {(mood === 'off'
              ? 'Playing from playlist'
              : `${moods[mood].label} mood`
            ).toUpperCase()}
          </Text>
          {/* The icon takes the accent colour while a mood is on. */}
          <Pressable
            onPress={() => setIsMoodMenuOpen((isOpen) => !isOpen)}
            layout={topBarButtonLayout}
          >
            <AppIcon
              name="audio-waveform"
              size={24}
              color={mood === 'off' ? colors.textPrimary : colors.accent}
            />
          </Pressable>
        </View>

        {/* The queue takes the height the rest leaves, centred in it. */}
        <View layout={{ flex: 1, justifyContent: 'center' }}>
          <QueueCarousel
            tracks={tracks}
            currentIndex={currentIndex}
            onPositionChange={onQueuePositionChange}
            onSelect={onSelectTrack}
          />
        </View>

        {/* Titles, progress and transport, kept together at the bottom. */}
        <View layout={{ gap: 16 }}>
          <View layout={{ gap: 4 }}>
            <Text
              fontSize={24}
              fontWeight="bold"
              color={colors.textPrimary}
              numberOfLines={1}
            >
              {track.title}
            </Text>
            <Text fontSize={17} color={colors.textSecondary} numberOfLines={1}>
              {track.artist}
            </Text>
          </View>

          <TrackProgress
            position={position}
            duration={duration}
            onSeek={onSeek}
          />

          <View
            layout={{
              marginTop: 8,
              flexDirection: 'row',
              alignItems: 'center',
              justifyContent: 'space-evenly',
            }}
          >
            <Pressable onPress={onPrevious} layout={{ padding: 12 }}>
              <AppIcon name="skip-back" size={32} color={colors.textPrimary} />
            </Pressable>
            <RoundButton
              icon={isPlaying ? 'pause' : 'play'}
              onPress={onTogglePlayback}
              loading={isLoading}
              size={72}
              color={colors.textPrimary}
              iconColor={colors.background}
            />
            <Pressable onPress={onNext} layout={{ padding: 12 }}>
              <AppIcon
                name="skip-forward"
                size={32}
                color={colors.textPrimary}
              />
            </Pressable>
          </View>
        </View>

        {isMoodMenuOpen && (
          <MoodMenu
            mood={mood}
            top={insets.top + topBarHeight}
            onChange={onMoodChange}
            onClose={() => setIsMoodMenuOpen(false)}
          />
        )}
      </View>
    </>
  );
});

export default PlayerSheet;
