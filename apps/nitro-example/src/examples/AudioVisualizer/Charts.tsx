import { useMemo, useRef, useState } from 'react';
import type { FC } from 'react';
import { View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';
import type { AnalyserNode } from 'nitro-audio-api';

import { colors } from '../../styles';
import { useCanvas, usePainter } from './Canvas';
import { getVisualizerLayout } from './layout';

/** Bars per half circle; the right half mirrors the left. */
const barsPerSide = 36;
/** Lowest and highest analyser bins the bars span, spaced logarithmically. */
const lowestBin = 2;
const highestBinShare = 0.8;
/**
 * Bars follow the signal level itself, as the original visualizer did: the
 * lower half of the bars is weighted down (from `bassWeight` at the lowest bar
 * up to 1 at the middle one), since music carries most of its energy there, and
 * the weighted level is expanded exponentially so loud passages stand out.
 */
const bassWeight = 0.7;
const levelExpansion = 2.5;
/** Weighted level (0–1, the analyser's byte range) that draws a full bar. */
const fullBarLevel = 0.95;
const quietBarOpacity = 0.35;
const loudBarOpacity = 0.95;

/** Points around the time-domain ring. */
const ringPoints = 128;
const ringOpacity = 0.7;

/**
 * Dot diameter in ring widths: wide enough for neighbouring dots to touch at
 * rest, so the ring reads as a line.
 */
const ringDotScale = 1.6;
/** The analyser's byte value for a zero sample. */
const timeDomainZero = 128;
const sides = [-1, 1] as const;

interface ChartProps {
  analyser: AnalyserNode;
}

function barWeight(bar: number) {
  const weightedBars = barsPerSide / 2;
  return bar < weightedBars
    ? bassWeight + ((1 - bassWeight) * bar) / weightedBars
    : 1;
}

function expandLevel(level: number) {
  return (
    (Math.exp(levelExpansion * level) - 1) /
    (Math.exp(levelExpansion * fullBarLevel) - 1)
  );
}

/**
 * First analyser bin of each bar, log-spaced so bass gets as many bars as
 * treble.
 */
function barBandEdges(frequencyBinCount: number) {
  const highestBin = Math.floor(frequencyBinCount * highestBinShare);
  const edges: number[] = [];
  for (let bar = 0; bar <= barsPerSide; bar += 1) {
    const bin = lowestBin * (highestBin / lowestBin) ** (bar / barsPerSide);
    edges.push(Math.round(bin));
  }
  return edges;
}

/**
 * Radial frequency bars in one accent: each bar's length and opacity follow its
 * band's loudest bin, and silence leaves a ring of dots.
 *
 * A bar is a full-length capsule inside a capsule-shaped window that clips it.
 * The window is turned to point outwards once; a frame only slides the bar
 * along it, so no layout pass runs and the round caps keep their shape.
 */
const FrequencyChart: FC<ChartProps> = ({ analyser }) => {
  const { size } = useCanvas();
  const layout = useMemo(() => getVisualizerLayout(size.width), [size.width]);
  const edges = useMemo(
    () => barBandEdges(analyser.frequencyBinCount),
    [analyser.frequencyBinCount]
  );
  const [data] = useState(() => new Uint8Array(analyser.frequencyBinCount));

  const windows = useRef<(ViewRef | null)[]>([]);
  const bars = useRef<(ViewRef | null)[]>([]);

  const { cx, cy, barRadius, barMaxLength, barWidth } = layout;
  const windowLength = barMaxLength + barWidth;

  usePainter(() => {
    analyser.getByteFrequencyData(data);

    for (let bar = 0; bar < barsPerSide; bar += 1) {
      let loudest = 0;
      const lastBin = Math.max(edges[bar], edges[bar + 1] - 1);
      for (let bin = edges[bar]; bin <= lastBin; bin += 1) {
        loudest = Math.max(loudest, data[bin]);
      }
      const level = Math.min(1, expandLevel((loudest / 255) * barWeight(bar)));
      const hiddenLength = (1 - level) * barMaxLength;
      const opacity =
        quietBarOpacity + (loudBarOpacity - quietBarOpacity) * level;

      for (let side = 0; side < sides.length; side += 1) {
        const index = bar * sides.length + side;
        bars.current[index]?.setTranslation(0, hiddenLength, 0);
        const barWindow = windows.current[index];
        if (barWindow) {
          barWindow.opacity = opacity;
        }
      }
    }
  }, layout);

  return (
    <>
      {Array.from({ length: barsPerSide }, (_, bar) => {
        // Bass at the top, treble meeting at the bottom, mirrored left and right.
        const offset = ((bar + 0.5) / barsPerSide) * Math.PI;

        return sides.map((side, sideIndex) => {
          const index = bar * sides.length + sideIndex;
          const angle = -Math.PI / 2 + side * offset;
          const middleRadius = barRadius + barMaxLength / 2;

          return (
            <View
              key={index}
              ref={(view) => {
                windows.current[index] = view;
              }}
              layout={{
                position: 'absolute',
                left: cx + Math.cos(angle) * middleRadius - barWidth / 2,
                top: cy + Math.sin(angle) * middleRadius - windowLength / 2,
                width: barWidth,
                height: windowLength,
                overflow: 'hidden',
              }}
              style={{
                cornerRadius: barWidth / 2,
                // The window's top edge is the bar's outer end.
                rotate: (angle * 180) / Math.PI + 90,
              }}
            >
              <View
                ref={(view) => {
                  bars.current[index] = view;
                }}
                layout={{ width: barWidth, height: windowLength }}
                style={{ cornerRadius: barWidth / 2, background: colors.blue }}
              />
            </View>
          );
        });
      })}
    </>
  );
};

const ringDirections = Array.from({ length: ringPoints }, (_, point) => {
  const angle = -Math.PI / 2 + (point / ringPoints) * 2 * Math.PI;
  return { cos: Math.cos(angle), sin: Math.sin(angle) };
});

/**
 * The waveform wrapped into a thin closed ring inside the bars: each point
 * moves in or out with the signal. Views cannot stroke a path, so the ring is
 * drawn as its points.
 */
const TimeChart: FC<ChartProps> = ({ analyser }) => {
  const { size } = useCanvas();
  const layout = useMemo(() => getVisualizerLayout(size.width), [size.width]);
  const [data] = useState(() => new Uint8Array(analyser.fftSize));
  const [deviations] = useState(() => new Float32Array(ringPoints));

  const dots = useRef<(ViewRef | null)[]>([]);

  const { cx, cy, ringRadius, ringAmplitude } = layout;
  const dotSize = layout.ringWidth * ringDotScale;

  usePainter(() => {
    analyser.getByteTimeDomainData(data);
    const samplesPerPoint = Math.max(
      1,
      Math.floor(analyser.fftSize / ringPoints)
    );

    // Each point averages its samples, which keeps the ring smooth.
    for (let point = 0; point < ringPoints; point += 1) {
      let sum = 0;
      for (let i = 0; i < samplesPerPoint; i += 1) {
        sum += data[point * samplesPerPoint + i] ?? timeDomainZero;
      }
      deviations[point] =
        (sum / samplesPerPoint - timeDomainZero) / timeDomainZero;
    }
    // The waveform doesn't end where it starts; tilting it by the difference
    // closes the ring without a kink at the seam.
    const drift = deviations[ringPoints - 1] - deviations[0];

    for (let point = 0; point < ringPoints; point += 1) {
      const deviation = deviations[point] - (drift * point) / ringPoints;
      const radius = ringRadius + deviation * ringAmplitude;
      const { cos, sin } = ringDirections[point];
      dots.current[point]?.setTranslation(cos * radius, sin * radius, 0);
    }
  }, layout);

  return (
    <View
      layout={{ position: 'absolute', left: cx, top: cy }}
      style={{ opacity: ringOpacity }}
    >
      {ringDirections.map((_, point) => (
        <View
          key={point}
          ref={(view) => {
            dots.current[point] = view;
          }}
          layout={{
            position: 'absolute',
            left: -dotSize / 2,
            top: -dotSize / 2,
            width: dotSize,
            height: dotSize,
          }}
          style={{ cornerRadius: dotSize / 2, background: colors.textPrimary }}
        />
      ))}
    </View>
  );
};

export default {
  TimeChart,
  FrequencyChart,
};
