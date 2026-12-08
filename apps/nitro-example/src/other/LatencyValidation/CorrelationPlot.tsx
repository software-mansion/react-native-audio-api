import { useMemo } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { Card } from '../../components';
import { colors, typography } from '../../styles';
import { Polyline, VerticalLine, type PlotPoint } from './plotShapes';
import type { CorrelationPoint } from './types';

interface CorrelationPlotProps {
  title: string;
  caption?: string;
  width: number;
  height?: number;
  points: CorrelationPoint[];
  bestLagMs: number | null;
  expectedLagMs: number;
}

const PEAK_DOT_RADIUS = 4;
const PEAK_DOT_CENTER_Y = 12;

function CorrelationPlot({
  title,
  caption,
  width,
  height = 120,
  points,
  bestLagMs,
  expectedLagMs,
}: CorrelationPlotProps) {
  const { path, bestX, expectedX, maxScore } = useMemo(() => {
    if (points.length === 0) {
      return {
        path: [] as PlotPoint[],
        bestX: null,
        expectedX: null,
        maxScore: 1,
      };
    }

    const minLag = points[0].lagMs;
    const maxLag = points[points.length - 1].lagMs;
    const lagSpan = Math.max(maxLag - minLag, 1);
    const maxScoreValue = Math.max(
      ...points.map((point) => point.score),
      0.001
    );

    const builtPath = points.map((point) => ({
      x: ((point.lagMs - minLag) / lagSpan) * width,
      y: height - (point.score / maxScoreValue) * (height * 0.82) - 8,
    }));

    return {
      path: builtPath,
      bestX:
        bestLagMs !== null ? ((bestLagMs - minLag) / lagSpan) * width : null,
      expectedX: ((expectedLagMs - minLag) / lagSpan) * width,
      maxScore: maxScoreValue,
    };
  }, [bestLagMs, expectedLagMs, height, points, width]);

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
        {expectedX !== null ? (
          <VerticalLine
            x={expectedX}
            height={height}
            color={colors.yellow}
            strokeWidth={1}
            dashed
          />
        ) : null}

        {bestX !== null ? (
          <VerticalLine
            x={bestX}
            height={height}
            color={colors.blue}
            strokeWidth={1.5}
          />
        ) : null}

        <Polyline points={path} color={colors.blue} strokeWidth={2} />

        {bestX !== null ? (
          <View
            layout={{
              position: 'absolute',
              left: bestX - PEAK_DOT_RADIUS,
              top: PEAK_DOT_CENTER_Y - PEAK_DOT_RADIUS,
              width: PEAK_DOT_RADIUS * 2,
              height: PEAK_DOT_RADIUS * 2,
            }}
            style={{ background: colors.blue, cornerRadius: PEAK_DOT_RADIUS }}
          />
        ) : null}
      </View>

      <View layout={{ gap: 4 }}>
        <Text color={colors.textSecondary} fontSize={11}>
          {`Peak score max=${maxScore.toFixed(3)}`}
        </Text>
        <Text color={colors.blue} fontSize={11}>
          {`Best lag ${bestLagMs !== null ? `${bestLagMs.toFixed(1)} ms` : '—'}`}
        </Text>
        <Text color={colors.yellow} fontSize={11}>
          {`Expected ${expectedLagMs.toFixed(1)} ms`}
        </Text>
      </View>
    </Card>
  );
}

export default CorrelationPlot;
