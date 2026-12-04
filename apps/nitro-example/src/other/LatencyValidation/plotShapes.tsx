import { View } from 'nitro-ui-renderer';

export interface PlotPoint {
  x: number;
  y: number;
}

/** More segments than this are thinner than a point apart on a phone. */
const MAX_SEGMENTS = 160;

/** Keeps the highest point of every bucket, so peaks survive the thinning. */
function thinOut(points: PlotPoint[]): PlotPoint[] {
  if (points.length <= MAX_SEGMENTS + 1) {
    return points;
  }

  const bucketSize = Math.ceil(points.length / MAX_SEGMENTS);
  const thinned: PlotPoint[] = [];
  for (let start = 0; start < points.length; start += bucketSize) {
    let highest = points[start];
    for (const point of points.slice(start, start + bucketSize)) {
      if (point.y < highest.y) {
        highest = point;
      }
    }
    thinned.push(highest);
  }
  return thinned;
}

interface PolylineProps {
  points: PlotPoint[];
  color: string;
  strokeWidth: number;
}

/**
 * A stroked path through `points`, in the coordinates of its parent. NitroUI
 * has no vector drawing, so every segment is a thin view turned to its slope.
 */
export function Polyline({ points, color, strokeWidth }: PolylineProps) {
  const vertices = thinOut(points);

  return (
    <>
      {vertices.slice(1).map((end, index) => {
        const start = vertices[index];
        const deltaX = end.x - start.x;
        const deltaY = end.y - start.y;
        // Overlaps the neighbours by the stroke width to close the joints.
        const length = Math.hypot(deltaX, deltaY) + strokeWidth;
        return (
          <View
            key={index}
            layout={{
              position: 'absolute',
              left: (start.x + end.x) / 2 - length / 2,
              top: (start.y + end.y) / 2 - strokeWidth / 2,
              width: length,
              height: strokeWidth,
            }}
            style={{
              background: color,
              cornerRadius: strokeWidth / 2,
              rotate: (Math.atan2(deltaY, deltaX) * 180) / Math.PI,
            }}
          />
        );
      })}
    </>
  );
}

interface VerticalLineProps {
  x: number;
  height: number;
  color: string;
  strokeWidth: number;
  dashed?: boolean;
}

const DASH_LENGTH = 4;

export function VerticalLine({
  x,
  height,
  color,
  strokeWidth,
  dashed = false,
}: VerticalLineProps) {
  const left = x - strokeWidth / 2;

  if (!dashed) {
    return (
      <View
        layout={{
          position: 'absolute',
          left,
          top: 0,
          width: strokeWidth,
          height,
        }}
        style={{ background: color }}
      />
    );
  }

  const dashCount = Math.ceil(height / (DASH_LENGTH * 2));
  return (
    <>
      {Array.from({ length: dashCount }, (_, index) => (
        <View
          key={index}
          layout={{
            position: 'absolute',
            left,
            top: index * DASH_LENGTH * 2,
            width: strokeWidth,
            height: DASH_LENGTH,
          }}
          style={{ background: color }}
        />
      ))}
    </>
  );
}
