import { useMemo } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { Card } from '../../components';
import { colors, typography } from '../../styles';
import { Polyline, VerticalLine, type PlotPoint } from './plotShapes';
import type { WaveformSeries } from './types';

interface PlotMarker {
  ratio: number;
  label: string;
  color: string;
}

interface WaveformPlotProps {
  title: string;
  caption?: string;
  width: number;
  height?: number;
  series: WaveformSeries[];
  markers?: PlotMarker[];
  xAxisLabel?: string;
  sharedScale?: boolean;
}

function buildEnvelopePath(
  points: number[],
  width: number,
  height: number,
  scaleMax: number
): PlotPoint[] {
  return points.map((point, index) => ({
    x: points.length <= 1 ? 0 : (index / (points.length - 1)) * width,
    y: height - (Math.abs(point) / scaleMax) * (height * 0.82) - 6,
  }));
}

function WaveformPlot({
  title,
  caption,
  width,
  height = 120,
  series,
  markers = [],
  xAxisLabel,
  sharedScale = false,
}: WaveformPlotProps) {
  const paths = useMemo(() => {
    const peak = (points: number[]) =>
      Math.max(...points.map((point) => Math.abs(point)), 0.001);
    const sharedMax = Math.max(...series.map((entry) => peak(entry.points)));

    return series.map((entry) => ({
      ...entry,
      path: buildEnvelopePath(
        entry.points,
        width,
        height,
        sharedScale ? sharedMax : peak(entry.points)
      ),
    }));
  }, [height, series, sharedScale, width]);

  return (
    <Card>
      <Text color={colors.textPrimary} fontSize={15} fontWeight="bold">
        {title}
      </Text>
      {caption ? <Text {...typography.hint}>{caption}</Text> : null}

      <View
        layout={{ width, height, overflow: 'hidden' }}
        style={{ background: colors.recess, cornerRadius: 12 }}
      >
        <View
          layout={{
            position: 'absolute',
            left: 0,
            top: height - 6,
            width,
            height: 1,
          }}
          style={{ background: colors.track }}
        />

        {markers.map((marker) => (
          <VerticalLine
            key={`${marker.label}-${marker.ratio}`}
            x={marker.ratio * width}
            height={height}
            color={marker.color}
            strokeWidth={1}
            dashed
          />
        ))}

        {paths.map((entry) => (
          <Polyline
            key={entry.label}
            points={entry.path}
            color={entry.color}
            strokeWidth={2}
          />
        ))}
      </View>

      <View layout={{ flexDirection: 'row', flexWrap: 'wrap', gap: 12 }}>
        {series.map((entry) => (
          <View
            key={entry.label}
            layout={{ alignItems: 'center', flexDirection: 'row', gap: 6 }}
          >
            <View
              layout={{ width: 10, height: 10 }}
              style={{ background: entry.color, cornerRadius: 2 }}
            />
            <Text color={colors.textSecondary} fontSize={11}>
              {entry.label}
            </Text>
          </View>
        ))}
      </View>

      {markers.length > 0 ? (
        <View layout={{ flexDirection: 'row', flexWrap: 'wrap', gap: 10 }}>
          {markers.map((marker) => (
            <Text
              key={marker.label}
              color={marker.color}
              fontSize={11}
              fontWeight="semibold"
            >
              {marker.label}
            </Text>
          ))}
        </View>
      ) : null}

      {xAxisLabel ? (
        <Text color={colors.textMuted} fontSize={11}>
          {xAxisLabel}
        </Text>
      ) : null}
    </Card>
  );
}

export default WaveformPlot;
