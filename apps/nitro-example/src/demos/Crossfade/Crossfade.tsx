import { useCallback, useEffect, useRef, useState } from 'react';
import { Text, useSafeAreaInsets, View } from 'nitro-ui-renderer';

import { AppIcon, ProgressBar, RoundButton, Spinner } from '../../components';
import { colors } from '../../styles';
import { usePan } from '../../ui/gestures';
import { Pressable } from '../../ui/Pressable';
import { useWindowSize } from '../../ui/useWindowSize';
import { formatClock } from '../../utils/formatClock';
import ArtworkStack from './ArtworkStack';
import CoverBackdrop, { type ProgressHandle } from './CoverBackdrop';
import CrossfadePlayer from './CrossfadePlayer';
import { TRACKS } from './tracks';

/** A skip button crossfades over this long while playing. */
const SKIP_CROSSFADE_MS = 3000;
/** While paused there's nothing to hear, so a skip only swaps the covers. */
const SKIP_SWAP_MS = 350;
/** A flick this fast (pt/s) moves on a track even if the swipe was short. */
const FLICK_VELOCITY = 450;
/** Share of the artwork width a swipe has to travel to move on a track. */
const COMMIT_SHARE = 0.3;
/**
 * How fast a released swipe closes on its track, per second: the slow pole of
 * the React Native app's overdamped spring (damping 100, stiffness 300), which
 * is all of its motion that can be seen.
 */
const SETTLE_RATE = (100 - Math.sqrt(100 ** 2 - 4 * 300)) / 2;
const SETTLE_MS = 1500;
/** The swipe area reaches this far above and below the artwork and title. */
const SWIPE_AREA_OUTSET = 12;
/** Gap between the screen edges and the player. */
const SCREEN_MARGIN = 36;
/** The title, progress and times sit this far inside the artwork's edges. */
const TEXT_INSET = 8;
const PLAY_BUTTON_SIZE = 66;
const HEART_BUTTON_SIZE = 40;
const DISABLED_OPACITY = 0.35;

const LAST_TRACK = TRACKS.length - 1;
const COVERS = TRACKS.map((track) => track.cover);

const easeInOutQuad = (t: number) =>
  t < 0.5 ? 2 * t * t : 1 - (-2 * t + 2) ** 2 / 2;

/**
 * A playlist you move through by swiping the artwork (or with the skip
 * buttons). `progress` is the index of the current track; while it's between
 * two indices both tracks play, crossfaded along an equal-power curve.
 */
function Crossfade() {
  const { width } = useWindowSize();
  const insets = useSafeAreaInsets();
  const playerWidth = width - 2 * SCREEN_MARGIN;
  const artworkSize = playerWidth - 2 * TEXT_INSET;

  const [isPlaying, setIsPlaying] = useState(false);
  const [currentTrack, setCurrentTrack] = useState(0);
  const [durations, setDurations] = useState<Record<number, number>>({});
  const [playbackPosition, setPlaybackPosition] = useState(0);
  const [likedTracks, setLikedTracks] = useState<Set<number>>(new Set());

  const player = useRef<CrossfadePlayer | null>(null);
  const artwork = useRef<ProgressHandle>(null);
  const backdrop = useRef<ProgressHandle>(null);

  /** Index of the current track; fractions are mid-crossfade. */
  const progress = useRef(0);
  const swipeStartTrack = useRef(0);
  const glideFrame = useRef(0);

  useEffect(() => {
    const instance = new CrossfadePlayer(TRACKS, {
      onPosition: setPlaybackPosition,
      onTrackLoaded: (index, duration) =>
        setDurations((loaded) => ({ ...loaded, [index]: duration })),
    });
    player.current = instance;
    instance.prepareAround(0);

    return () => {
      player.current = null;
      instance.close();
    };
  }, []);

  useEffect(() => {
    player.current?.prepareAround(currentTrack);
  }, [currentTrack]);

  /** Moves the covers, the backdrop and the mix together. */
  const showProgress = useCallback((mix: number) => {
    progress.current = mix;
    artwork.current?.setProgress(mix);
    backdrop.current?.setProgress(mix);
    player.current?.setMix(mix);
  }, []);

  const stopGlide = useCallback(() => {
    if (glideFrame.current !== 0) {
      cancelAnimationFrame(glideFrame.current);
      glideFrame.current = 0;
    }
  }, []);

  /** Takes `progress` to `track` over `durationMs`, along `curve` (0..1 → 0..1). */
  const glideTo = useCallback(
    (track: number, durationMs: number, curve: (t: number) => number) => {
      stopGlide();
      const from = progress.current;
      const startedAt = Date.now();
      const step = () => {
        const t = Math.min(1, (Date.now() - startedAt) / durationMs);
        showProgress(t === 1 ? track : from + (track - from) * curve(t));
        glideFrame.current = t < 1 ? requestAnimationFrame(step) : 0;
      };
      glideFrame.current = requestAnimationFrame(step);
    },
    [showProgress, stopGlide]
  );

  useEffect(() => stopGlide, [stopGlide]);

  const play = useCallback(async () => {
    setIsPlaying(true);
    await player.current?.play();
  }, []);

  const pause = useCallback(async () => {
    setIsPlaying(false);
    await player.current?.pause();
  }, []);

  const crossfadeTo = useCallback(
    (track: number) => {
      if (track < 0 || track > LAST_TRACK || track === currentTrack) {
        return;
      }
      glideTo(
        track,
        isPlaying ? SKIP_CROSSFADE_MS : SKIP_SWAP_MS,
        easeInOutQuad
      );
      setCurrentTrack(track);
    },
    [currentTrack, glideTo, isPlaying]
  );

  const panGesture = usePan({
    onBegin: () => {
      stopGlide();
      swipeStartTrack.current = Math.round(progress.current);
    },
    onChange: (event) => {
      // One swipe moves at most one track either way.
      const start = swipeStartTrack.current;
      const next = start - event.translationX / artworkSize;
      showProgress(
        Math.min(
          Math.min(LAST_TRACK, start + 1),
          Math.max(Math.max(0, start - 1), next)
        )
      );
    },
    onEnd: (event) => {
      const start = swipeStartTrack.current;
      const travelled = progress.current - start;
      const direction = Math.sign(travelled);
      // Swiping left (negative velocity) moves forward through the list.
      const flickDirection = -Math.sign(event.velocityX);
      const speed = Math.abs(event.velocityX);
      const isFlickForward =
        speed > FLICK_VELOCITY &&
        (direction === 0 || flickDirection === direction);
      // Cancelling takes a clearly deliberate flick back, so a slow drag that
      // jitters backwards as the finger lifts still lands.
      const isFlickBack =
        speed > 2 * FLICK_VELOCITY && flickDirection === -direction;
      let track = start;
      if (isFlickForward) {
        track = start + flickDirection;
      } else if (!isFlickBack && Math.abs(travelled) > COMMIT_SHARE) {
        track = start + direction;
      }
      track = Math.min(LAST_TRACK, Math.max(0, track));
      const settled = 1 - Math.exp((-SETTLE_RATE * SETTLE_MS) / 1000);
      glideTo(
        track,
        SETTLE_MS,
        (t) => (1 - Math.exp((-SETTLE_RATE * SETTLE_MS * t) / 1000)) / settled
      );
      setCurrentTrack(track);
    },
  });

  const duration = durations[currentTrack] ?? 0;
  const isCurrentTrackLoaded = duration > 0;
  const position = isCurrentTrackLoaded ? playbackPosition % duration : 0;
  const elapsedShare = isCurrentTrackLoaded ? position / duration : 0;
  const track = TRACKS[currentTrack];
  const isLiked = likedTracks.has(currentTrack);

  const toggleLiked = () =>
    setLikedTracks((liked) => {
      const next = new Set(liked);
      if (!next.delete(currentTrack)) {
        next.add(currentTrack);
      }
      return next;
    });

  return (
    <View layout={{ flex: 1 }} style={{ background: colors.background }}>
      <CoverBackdrop ref={backdrop} covers={COVERS} initialProgress={0} />
      <View
        layout={{
          flex: 1,
          paddingTop: insets.top,
          paddingBottom: insets.bottom,
          alignItems: 'center',
          justifyContent: 'center',
        }}
      >
        <View layout={{ width: playerWidth, gap: 18 }}>
          {/* Swipes start anywhere across the screen over the artwork and title. */}
          <View
            gestureRecognizers={panGesture}
            layout={{
              gap: 18,
              marginVertical: -SWIPE_AREA_OUTSET,
              paddingVertical: SWIPE_AREA_OUTSET,
              marginHorizontal: -SCREEN_MARGIN,
              paddingHorizontal: SCREEN_MARGIN,
            }}
          >
            <ArtworkStack
              ref={artwork}
              covers={COVERS}
              initialProgress={0}
              size={artworkSize}
            />

            <View
              layout={{
                marginTop: 14,
                paddingHorizontal: TEXT_INSET,
                flexDirection: 'row',
                alignItems: 'center',
                gap: 12,
              }}
            >
              <View layout={{ flex: 1 }}>
                <Text
                  fontSize={21}
                  fontWeight="bold"
                  color={colors.textPrimary}
                  numberOfLines={1}
                >
                  {track.title}
                </Text>
                <Text
                  fontSize={15}
                  color={colors.textSecondary}
                  numberOfLines={1}
                  layout={{ marginTop: 2 }}
                >
                  {track.artist}
                </Text>
              </View>
              <RoundButton
                variant="glass"
                icon="heart"
                onPress={toggleLiked}
                size={HEART_BUTTON_SIZE}
                iconSize={19}
                iconColor={isLiked ? colors.accent : colors.textPrimary}
              />
            </View>
          </View>

          <View>
            <ProgressBar
              progress={elapsedShare}
              color={colors.textPrimary}
              layout={{ marginHorizontal: TEXT_INSET }}
            />
            <View
              layout={{
                marginTop: 6,
                marginHorizontal: TEXT_INSET,
                flexDirection: 'row',
                justifyContent: 'space-between',
              }}
            >
              <Text fontSize={12} color={colors.textSecondary}>
                {formatClock(position)}
              </Text>
              <Text fontSize={12} color={colors.textSecondary}>
                {`−${formatClock(duration - position)}`}
              </Text>
            </View>
          </View>

          <View
            layout={{
              flexDirection: 'row',
              alignItems: 'center',
              justifyContent: 'center',
              gap: 38,
            }}
          >
            <View
              style={{ opacity: currentTrack === 0 ? DISABLED_OPACITY : 1 }}
            >
              <Pressable
                onPress={() => crossfadeTo(currentTrack - 1)}
                disabled={currentTrack === 0}
                layout={{ padding: 8 }}
              >
                <AppIcon
                  name="skip-back"
                  size={30}
                  color={colors.textPrimary}
                />
              </Pressable>
            </View>
            <Pressable
              onPress={isPlaying ? pause : play}
              layout={{
                width: PLAY_BUTTON_SIZE,
                height: PLAY_BUTTON_SIZE,
                alignItems: 'center',
                justifyContent: 'center',
              }}
              style={{
                cornerRadius: PLAY_BUTTON_SIZE / 2,
                background: colors.textPrimary,
              }}
            >
              {isPlaying && !isCurrentTrackLoaded ? (
                <Spinner color={colors.background} />
              ) : (
                <AppIcon
                  name={isPlaying ? 'pause' : 'play'}
                  size={28}
                  color={colors.background}
                />
              )}
            </Pressable>
            <View
              style={{
                opacity: currentTrack === LAST_TRACK ? DISABLED_OPACITY : 1,
              }}
            >
              <Pressable
                onPress={() => crossfadeTo(currentTrack + 1)}
                disabled={currentTrack === LAST_TRACK}
                layout={{ padding: 8 }}
              >
                <AppIcon
                  name="skip-forward"
                  size={30}
                  color={colors.textPrimary}
                />
              </Pressable>
            </View>
          </View>
        </View>
      </View>
    </View>
  );
}

export default Crossfade;
