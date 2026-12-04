import { memo, useCallback, useEffect, useLayoutEffect, useRef } from 'react';
import { Image, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { colors } from '../../styles';
import { usePan, useTap } from '../../ui/gestures';
import { useWindowSize } from '../../ui/useWindowSize';
import type { Track } from '../Crossfade/tracks';

const maxCoverSize = 280;

/** Side of the current cover on a screen `screenWidth` wide. */
export function queueCoverSize(screenWidth: number) {
  return Math.min(screenWidth * 0.56, maxCoverSize);
}

/** Corner radius of a cover. */
const coverCornerRadius = 8;
const backShadowColor = '#00000040';
const frontShadowColor = '#00000066';
/** Share of a step a swipe has to travel to move on a track. */
const commitShare = 0.3;
/** A flick this fast (pt/s) moves on a track even if the swipe was short. */
const flickVelocity = 450;
/** How much of the drag past one track (or the queue's ends) still moves it. */
const rubberBandFactor = 0.3;
const settleStiffness = 220;
/** Natural frequency (rad/s) of the settle spring, at the default mass of 1. */
const settleFrequency = Math.sqrt(settleStiffness);
/** Closer than this to its track (in tracks), a glide lands on it. */
const settledDistance = 0.0005;
/**
 * Fastest start of a glide, in tracks per second. A critically damped spring
 * that starts at v passes its target by at most v / (e × frequency); this keeps
 * a hard flick's overshoot under a fifth of a track.
 */
const maxGlideSpeed = 0.2 * Math.E * settleFrequency;

/** `value` clamped to `min..max`, with the excess eased instead of cut off. */
function rubberBand(value: number, min: number, max: number) {
  if (value < min) {
    return min - (min - value) * rubberBandFactor;
  }
  if (value > max) {
    return max + (value - max) * rubberBandFactor;
  }
  return value;
}

/** Scale and opacity of the previous and next covers, beside the current one. */
const neighbourScale = 0.84;
const neighbourOpacity = 0.6;
/** Share of a neighbour's width tucked behind the current cover. */
const neighbourTuck = 0.2;

/**
 * Distance between the centres of neighbouring covers: the neighbours sit
 * slightly behind the current cover and run off the screen's edges.
 */
function coverSpacing(size: number) {
  return size / 2 + neighbourScale * size * (0.5 - neighbourTuck);
}

interface QueueCarouselProps {
  tracks: Track[];
  currentIndex: number;
  /**
   * The fractional index of the centred cover, reported every time it moves:
   * the backdrop blends along with it.
   */
  onPositionChange: (position: number) => void;
  onSelect: (index: number) => void;
}

type Layer = 'back' | 'front';

interface QueueCoverProps {
  track: Track;
  index: number;
  size: number;
  /**
   * `front` draws only while this cover is the nearest to the centre, over
   * every `back` cover; see `QueueCarousel`.
   */
  layer: Layer;
  onMount: (layer: Layer, index: number, view: ViewRef | null) => void;
  onPress: (index: number) => void;
}

/**
 * Takes no per-track props, so changing track doesn't re-render the covers; the
 * carousel moves them through their refs.
 */
const QueueCover = memo(function QueueCover({
  track,
  index,
  size,
  layer,
  onMount,
  onPress,
}: QueueCoverProps) {
  const isFront = layer === 'front';
  const tap = useTap(() => onPress(index), !isFront);

  return (
    <View
      ref={(view) => onMount(layer, index, view)}
      gestureRecognizers={isFront ? undefined : tap}
      layout={{
        position: 'absolute',
        left: '50%',
        top: 0,
        marginLeft: -size / 2,
        width: size,
        height: size,
      }}
      style={{
        cornerRadius: coverCornerRadius,
        background: colors.recess,
        // Falls on the neighbours, so they read as behind the current cover.
        boxShadow: [
          {
            offsetX: 0,
            offsetY: 8,
            blurRadius: 16,
            color: isFront ? frontShadowColor : backShadowColor,
          },
        ],
      }}
    >
      <Image
        image={track.cover}
        resizeMode="cover"
        isUserInteractionEnabled={false}
        layout={{ width: size, height: size }}
        style={{ cornerRadius: coverCornerRadius }}
      />
    </View>
  );
});

/**
 * The play queue around the current track: its cover in the middle, with the
 * previous and next ones slightly behind it, peeking in at the sides.
 *
 * Overlapping covers need a stacking order, and NitroUI stacks by sibling order
 * alone. So every cover is drawn twice: once in the back layer, and once in a
 * front layer where only the cover nearest the centre is opaque. Opacity is set
 * in the same frame as the transforms, so the nearest cover is always on top.
 *
 * Swiping moves one track either way and tapping a neighbour jumps to it; the
 * track starts playing at once while the queue glides to centre it.
 */
const QueueCarousel = memo(function QueueCarousel({
  tracks,
  currentIndex,
  onPositionChange,
  onSelect,
}: QueueCarouselProps) {
  const { width } = useWindowSize();
  const size = queueCoverSize(width);
  // A swipe of one cover spacing moves the queue by one track, so the covers
  // stay under the finger.
  const stepWidth = coverSpacing(size);
  /** Covers further from the centre than this many tracks are off screen. */
  const reach = Math.ceil((width + size) / 2 / stepWidth) + 2;
  const lastIndex = tracks.length - 1;

  const covers = useRef<Record<Layer, (ViewRef | null)[]>>({
    back: [],
    front: [],
  });
  const onCoverMount = useCallback(
    (layer: Layer, index: number, view: ViewRef | null) => {
      covers.current[layer][index] = view;
    },
    []
  );

  /** Fractional index of the centred cover. */
  const position = useRef(currentIndex);
  /** The track the queue is gliding to, ahead of the screen's selection. */
  const target = useRef(currentIndex);
  /** The screen's current track, as last reported. */
  const selected = useRef(currentIndex);
  const dragOrigin = useRef(currentIndex);
  const glideFrame = useRef(0);

  /** Puts the covers where `next` has them; `all` includes the ones off screen. */
  const moveTo = useCallback(
    (next: number, all = false) => {
      position.current = next;
      for (let index = 0; index <= lastIndex; index += 1) {
        const distance = index - next;
        if (!all && Math.abs(distance) > reach) {
          continue;
        }
        // Covers further than one step are off screen; they keep the neighbour look.
        const steps = Math.min(Math.abs(distance), 1);
        const isCurrent = Math.abs(distance) < 0.5;
        const scale = 1 - steps * (1 - neighbourScale);
        const back = covers.current.back[index];
        const front = covers.current.front[index];
        if (back) {
          back.setTranslation(distance * stepWidth, 0, 0);
          back.setScale(scale, scale, 1);
          back.opacity = 1 - steps * (1 - neighbourOpacity);
        }
        if (front) {
          front.setTranslation(distance * stepWidth, 0, 0);
          front.setScale(scale, scale, 1);
          front.opacity = isCurrent ? 1 : 0;
        }
      }
      onPositionChange(next);
    },
    [lastIndex, onPositionChange, reach, stepWidth]
  );

  const stopGlide = useCallback(() => {
    if (glideFrame.current !== 0) {
      cancelAnimationFrame(glideFrame.current);
      glideFrame.current = 0;
    }
  }, []);

  /**
   * Glides to `index` from `velocity` (tracks/s) as a critically damped spring,
   * so the covers settle without wobbling.
   */
  const springTo = useCallback(
    (index: number, velocity: number) => {
      stopGlide();
      const offset = position.current - index;
      const drift = velocity + settleFrequency * offset;
      const startedAt = Date.now();
      const step = () => {
        const t = (Date.now() - startedAt) / 1000;
        const remaining = (offset + drift * t) * Math.exp(-settleFrequency * t);
        const hasSettled =
          Math.abs(remaining) < settledDistance && t * settleFrequency > 1;
        moveTo(hasSettled ? index : index + remaining);
        glideFrame.current = hasSettled ? 0 : requestAnimationFrame(step);
      };
      glideFrame.current = requestAnimationFrame(step);
    },
    [moveTo, stopGlide]
  );

  /** Selects `index` and glides there from `velocity` (tracks/s). */
  const glideTo = useCallback(
    (index: number, velocity: number) => {
      const startVelocity = Math.min(
        maxGlideSpeed,
        Math.max(-maxGlideSpeed, velocity)
      );
      target.current = index;
      springTo(index, startVelocity);
      // Plays right away; the screen's re-render can't disturb the glide, as
      // the covers take no per-track props and stack by opacity.
      if (index !== selected.current) {
        onSelect(index);
      }
    },
    [onSelect, springTo]
  );

  const onCoverPress = useCallback(
    (index: number) => glideTo(index, 0),
    [glideTo]
  );

  // First placement, and again when the screen's size moves the covers.
  useLayoutEffect(() => {
    moveTo(position.current, true);
  }, [moveTo]);

  // The transport buttons, the playlist and the end of a track change the
  // track from outside. A glide that ended in this selection is already there.
  useEffect(() => {
    selected.current = currentIndex;
    if (target.current !== currentIndex) {
      target.current = currentIndex;
      springTo(currentIndex, 0);
    }
  }, [currentIndex, springTo]);

  useEffect(() => stopGlide, [stopGlide]);

  const pan = usePan({
    onBegin: () => {
      // Picks the queue up where it is, even mid-glide, without a jump.
      stopGlide();
      dragOrigin.current = position.current;
    },
    onChange: (event) => {
      const start = target.current;
      moveTo(
        rubberBand(
          dragOrigin.current - event.translationX / stepWidth,
          Math.max(0, start - 1),
          Math.min(lastIndex, start + 1)
        )
      );
    },
    onEnd: (event) => {
      const start = target.current;
      const travelled = position.current - start;
      // Swiping left (negative velocity) moves forward through the queue.
      const flickDirection = -Math.sign(event.velocityX);
      let next = start;
      if (Math.abs(event.velocityX) > flickVelocity) {
        next = start + flickDirection;
      } else if (Math.abs(travelled) > commitShare) {
        next = start + Math.sign(travelled);
      }
      next = Math.min(lastIndex, Math.max(0, next));
      // The glide starts at the finger's speed, in tracks per second.
      glideTo(next, -event.velocityX / stepWidth);
    },
  });

  return (
    <View gestureRecognizers={pan} layout={{ height: size }}>
      {tracks.map((track, index) => (
        <QueueCover
          key={index}
          track={track}
          index={index}
          size={size}
          layer="back"
          onMount={onCoverMount}
          onPress={onCoverPress}
        />
      ))}
      {/* Touches pass through to the back layer's covers. */}
      <View
        isUserInteractionEnabled={false}
        layout={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }}
      >
        {tracks.map((track, index) => (
          <QueueCover
            key={index}
            track={track}
            index={index}
            size={size}
            layer="front"
            onMount={onCoverMount}
            onPress={onCoverPress}
          />
        ))}
      </View>
    </View>
  );
});

export default QueueCarousel;
