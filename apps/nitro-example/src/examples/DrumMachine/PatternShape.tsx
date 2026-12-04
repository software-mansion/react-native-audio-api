import { useMemo } from 'react';
import type { FC } from 'react';
import { View } from 'nitro-ui-renderer';

import { getAngle, getPointCX, getPointCY } from './skiUtils';
import instruments from './instruments';
import type { Pattern } from '../../utils/usePlayer';
import { buttonRadius, getRingRadius, numBeats } from './constants';
import type { SequencerGeometry } from './constants';
import type { XYPoint } from './types';

const outlineWidth = 1.2;

interface PatternShapeProps {
  pattern: Pattern;
  geometry: SequencerGeometry;
}

interface EdgeProps {
  from: XYPoint;
  to: XYPoint;
  color: string;
}

/** A straight segment: a thin view turned around its middle. */
const Edge: FC<EdgeProps> = ({ from, to, color }) => {
  const length = Math.hypot(to.x - from.x, to.y - from.y);
  const degrees = (Math.atan2(to.y - from.y, to.x - from.x) * 180) / Math.PI;

  return (
    <View
      layout={{
        position: 'absolute',
        left: (from.x + to.x) / 2 - length / 2,
        top: (from.y + to.y) / 2 - outlineWidth / 2,
        width: length,
        height: outlineWidth,
      }}
      style={{ background: color, rotate: degrees }}
    />
  );
};

/**
 * The enabled steps of one instrument, joined into a polygon outline. Views
 * cannot fill an arbitrary polygon, so only its edges are drawn.
 */
const PatternShape: FC<PatternShapeProps> = (props) => {
  const { pattern, geometry } = props;

  const instrument = useMemo(
    () => instruments.find((ins) => ins.name === pattern.instrumentName),
    [pattern.instrumentName]
  );

  const points = useMemo(() => {
    if (!instrument) {
      return [];
    }

    const radius = getRingRadius(geometry, instrument);
    const { cPoint } = geometry;
    const pathPoints: XYPoint[] = [];

    pattern.steps.forEach((enabled, index) => {
      if (!enabled) {
        return;
      }

      const angle = getAngle(index, numBeats);
      pathPoints.push({
        x: getPointCX(angle, radius, cPoint.x),
        y: getPointCY(angle, radius, cPoint.y),
      });
    });

    return pathPoints;
  }, [pattern, instrument, geometry]);

  if (!points.length || !instrument) {
    return null;
  }

  return (
    <>
      {points.length > 1 &&
        points.map((point, index) => (
          <Edge
            key={`${instrument.name}-edge-${index}`}
            from={point}
            to={points[(index + 1) % points.length]}
            color={`${instrument.color}4D`}
          />
        ))}
      {points.map((point, index) => (
        <View
          key={`${instrument.name}-${index}`}
          layout={{
            position: 'absolute',
            left: point.x - buttonRadius,
            top: point.y - buttonRadius,
            width: buttonRadius * 2,
            height: buttonRadius * 2,
          }}
          style={{ cornerRadius: buttonRadius, background: instrument.color }}
        />
      ))}
    </>
  );
};

export default PatternShape;
