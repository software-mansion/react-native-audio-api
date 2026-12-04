import { memo, useEffect, useRef, useState } from 'react';
import type { RefObject } from 'react';
import { Text, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { audioRecorder as Recorder } from '../../singletons';
import { colors, layout } from '../../styles';
import { formatClock } from '../../utils/formatClock';
import { useWindowSize } from '../../ui/useWindowSize';
import { levelFromAmplitude } from './levels';
import { RecordingState } from './types';

const sampleRate = 48000;
/** Samples per recorder callback (about 43 ms at 48 kHz). */
const chunkLength = 2048;
/** Callbacks folded into one bar, so a bar covers about 128 ms. */
const chunksPerBar = 3;
const barPeriodMs = ((chunkLength * chunksPerBar) / sampleRate) * 1000;
const barsPerSecond = 1000 / barPeriodMs;

const barStep = 5.6;
const barWidth = 3;
/** Bar views kept for drawing; more than the lane ever shows. */
const barCapacity = 96;

const waveHeight = 112;
const maxBarHeight = waveHeight * 0.8;
const rulerHeight = 22;
const laneHeight = waveHeight + rulerHeight;
/** The playhead sits this far across the lane; the future is to its right. */
const playheadPosition = 0.71;
const rulerIntervalSeconds = 2;
const rulerLabelWidth = 40;
const futureDotSize = 2.8;

const barSlots = Array.from({ length: barCapacity }, (_, slot) => slot);

/**
 * The pool of bar views, hidden until the recorder places them. Memoized with
 * no changing props: a re-render would put back the hidden, unplaced look.
 */
const WaveBars = memo(function WaveBars({
  bars,
}: {
  bars: RefObject<(ViewRef | null)[]>;
}) {
  return (
    <>
      {barSlots.map((slot) => (
        <View
          key={slot}
          ref={(view) => {
            bars.current[slot] = view;
          }}
          layout={{
            position: 'absolute',
            left: 0,
            top: (waveHeight - maxBarHeight) / 2,
            width: barWidth,
            height: maxBarHeight,
          }}
          style={{
            cornerRadius: barWidth / 2,
            background: colors.textPrimary,
            opacity: 0,
          }}
        />
      ))}
    </>
  );
});

interface RecordingLaneProps {
  state: RecordingState;
  isInterrupted: boolean;
}

/**
 * Live input level as capsule bars scrolling left past a fixed red playhead, on
 * a recessed lane with a time ruler. The recorder's audio callback folds the
 * input into one bar every `barPeriodMs`; a frame loop scrolls smoothly between
 * bars and stops when no new bar arrives (paused or interrupted).
 *
 * The bars and ruler labels sit on one strip that the frame loop moves through
 * its ref; a bar view is placed and sized once, when its bar is captured.
 */
function RecordingLane({ state, isInterrupted }: RecordingLaneProps) {
  const { width: windowWidth } = useWindowSize();
  const [width, setWidth] = useState(0);
  /** First ruler mark worth drawing, in seconds; the rest follow from it. */
  const [firstMark, setFirstMark] = useState(0);

  const lane = useRef<ViewRef>(null);
  const strip = useRef<ViewRef>(null);
  const futureDots = useRef<ViewRef>(null);
  const bars = useRef<(ViewRef | null)[]>([]);

  const barCount = useRef(0);
  const pendingPeak = useRef(0);
  const pendingChunks = useRef(0);
  const isCapturing = useRef(false);
  /** When the latest bar arrived, on the frame loop's clock. */
  const lastBarAt = useRef(0);

  useEffect(() => {
    const frame = requestAnimationFrame(() =>
      setWidth(lane.current?.getFrame().width ?? 0)
    );
    return () => cancelAnimationFrame(frame);
  }, [windowWidth]);

  useEffect(() => {
    isCapturing.current = state === RecordingState.Recording && !isInterrupted;

    if (state === RecordingState.Idle) {
      barCount.current = 0;
      pendingPeak.current = 0;
      pendingChunks.current = 0;
      bars.current.forEach((bar) => {
        if (bar) {
          bar.opacity = 0;
        }
      });
    }
  }, [state, isInterrupted]);

  useEffect(() => {
    // Fed only while a session records; isCapturing drops paused and interrupted audio.
    const onAudioReady: Parameters<typeof Recorder.onAudioReady>[1] = ({
      buffer,
    }) => {
      if (!isCapturing.current) {
        return;
      }

      const audioData = buffer.getChannelData(0);
      let peak = pendingPeak.current;
      for (let i = 0; i < audioData.length; i++) {
        peak = Math.max(peak, Math.abs(audioData[i]!));
      }
      pendingPeak.current = peak;
      pendingChunks.current += 1;

      if (pendingChunks.current < chunksPerBar) {
        return;
      }

      const index = barCount.current;
      const bar = bars.current[index % barCapacity];
      if (bar) {
        const height = Math.max(
          barWidth,
          levelFromAmplitude(peak) * maxBarHeight
        );
        bar.setTranslation((index + 0.5) * barStep - barWidth / 2, 0, 0);
        bar.setScale(1, height / maxBarHeight, 1);
        bar.opacity = 0.85;
      }
      barCount.current += 1;
      lastBarAt.current = Date.now();
      pendingPeak.current = 0;
      pendingChunks.current = 0;
    };

    try {
      Recorder.onAudioReady(
        { sampleRate, bufferLength: chunkLength, channelCount: 1 },
        onAudioReady
      );
    } catch (error) {
      console.warn('The level callback could not be prepared', error);
    }

    return () => {
      Recorder.clearOnAudioReady();
    };
  }, []);

  useEffect(() => {
    if (width === 0) {
      return;
    }

    const playheadX = width * playheadPosition;
    const visibleSeconds = width / barStep / barsPerSecond;
    let shownHead = -1;
    let shownFirstMark = -1;
    let frame = 0;

    const draw = () => {
      frame = requestAnimationFrame(draw);

      const count = barCount.current;
      const sinceLastBar = Math.min(
        1,
        (Date.now() - lastBarAt.current) / barPeriodMs
      );
      // Recording time at the playhead, in bars; it eases toward the next bar
      // while it is being captured, and holds when none arrives.
      const head =
        count === 0 && !isCapturing.current ? 0 : count + sinceLastBar;
      if (head === shownHead) {
        return;
      }
      shownHead = head;

      strip.current?.setTranslation(playheadX - head * barStep, 0, 0);
      // The dots are all alike, so they only move within one step and repeat.
      futureDots.current?.setTranslation(-(head % 1) * barStep, 0, 0);

      const headSeconds = head / barsPerSecond;
      const mark =
        Math.max(
          0,
          Math.floor((headSeconds - visibleSeconds) / rulerIntervalSeconds)
        ) * rulerIntervalSeconds;
      if (mark !== shownFirstMark) {
        shownFirstMark = mark;
        setFirstMark(mark);
      }
    };
    frame = requestAnimationFrame(draw);

    return () => cancelAnimationFrame(frame);
  }, [width]);

  const playheadX = width * playheadPosition;
  const futureDotCount =
    width === 0 ? 0 : Math.ceil((width - playheadX) / barStep) + 1;
  const rulerMarkCount =
    width === 0
      ? 0
      : Math.ceil(
          (2 * width) / barStep / barsPerSecond / rulerIntervalSeconds
        ) + 1;

  return (
    <View
      ref={lane}
      layout={{ height: laneHeight, overflow: 'hidden' }}
      style={{ cornerRadius: layout.cardRadius, background: colors.recess }}
    >
      {/* Its left edge is recording time zero. */}
      <View
        ref={strip}
        layout={{ position: 'absolute', left: 0, top: 0, height: laneHeight }}
      >
        <WaveBars bars={bars} />
        {Array.from({ length: rulerMarkCount }, (_, mark) => {
          const second = firstMark + mark * rulerIntervalSeconds;
          return (
            <Text
              key={second}
              fontSize={10}
              color={colors.textMuted}
              textAlign="center"
              numberOfLines={1}
              layout={{
                position: 'absolute',
                left: second * barsPerSecond * barStep - rulerLabelWidth / 2,
                top: waveHeight + 2,
                width: rulerLabelWidth,
              }}
            >
              {formatClock(second)}
            </Text>
          );
        })}
      </View>

      <View
        ref={futureDots}
        layout={{ position: 'absolute', left: 0, top: 0, height: waveHeight }}
      >
        {Array.from({ length: futureDotCount }, (_, dot) => (
          <View
            key={dot}
            layout={{
              position: 'absolute',
              left: playheadX + (dot + 1.5) * barStep - futureDotSize / 2,
              top: (waveHeight - futureDotSize) / 2,
              width: futureDotSize,
              height: futureDotSize,
            }}
            style={{
              cornerRadius: futureDotSize / 2,
              background: colors.textPrimary,
              opacity: 0.25,
            }}
          />
        ))}
      </View>

      {width > 0 && (
        <>
          <View
            layout={{
              position: 'absolute',
              left: playheadX - 1,
              top: 4,
              width: 2,
              height: waveHeight - 8,
            }}
            style={{ background: colors.accent }}
          />
          <View
            layout={{
              position: 'absolute',
              left: playheadX - 4,
              top: 1,
              width: 8,
              height: 8,
            }}
            style={{ cornerRadius: 4, background: colors.accent }}
          />
        </>
      )}
    </View>
  );
}

export default RecordingLane;
