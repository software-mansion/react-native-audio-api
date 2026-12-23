import { View } from 'nitro-ui-renderer';

import { Label } from '../ui/Label';
import { Fly } from '../ui/motion';
import type { Grade } from './Match';

const shardCount = 9;
const shardAngles = Array.from(
  { length: shardCount },
  (_, i) => (i / shardCount) * 2 * Math.PI
);

export interface Burst {
  id: number;
  /** Centre of the hit tile. */
  x: number;
  y: number;
  color: string;
  grade: Grade;
}

interface BurstViewProps extends Burst {
  laneWidth: number;
  tileHeight: number;
}

/** A hit tile: a beam up its lane, a flash, a ring and shards flying out. */
export function BurstView({
  id,
  x,
  y,
  color,
  grade,
  laneWidth,
  tileHeight,
}: BurstViewProps) {
  const reach = grade === 'perfect' ? 150 : 95;
  const ring = laneWidth * 0.9;
  return (
    <>
      <Fly
        from={{ opacity: 0.75 }}
        to={{ opacity: 0 }}
        duration={0.45}
        layout={{
          position: 'absolute',
          left: x - laneWidth / 2,
          top: 0,
          width: laneWidth,
          height: y,
        }}
        style={{
          background: {
            type: 'linear-gradient',
            colors: ['rgba(255,255,255,0)', color],
            start: { x: 0.5, y: 0 },
            end: { x: 0.5, y: 1 },
          },
        }}
      />
      <Fly
        from={{ scale: 1, opacity: 1 }}
        to={{ scale: 1.55, opacity: 0 }}
        duration={0.32}
        layout={{
          position: 'absolute',
          left: x - laneWidth / 2 + 5,
          top: y - tileHeight / 2,
          width: laneWidth - 10,
          height: tileHeight,
        }}
        style={{ background: '#ffffff', cornerRadius: 18 }}
      />
      <Fly
        from={{ scale: 0.2, opacity: 1 }}
        to={{ scale: 2.6, opacity: 0 }}
        duration={0.55}
        layout={{
          position: 'absolute',
          left: x - ring / 2,
          top: y - ring / 2,
          width: ring,
          height: ring,
          borderWidth: 4,
        }}
        style={{ borderColor: color, cornerRadius: ring / 2 }}
      />
      {shardAngles.map((angle, index) => {
        const turned = angle + id;
        const distance = reach * (0.6 + ((index * 7 + id) % 5) / 8);
        return (
          <Fly
            key={angle}
            from={{ rotate: 45 }}
            to={{
              x: Math.cos(turned) * distance,
              y: Math.sin(turned) * distance,
              scale: 0.1,
              rotate: 260,
              opacity: 0.2,
            }}
            duration={0.6}
            layout={{
              position: 'absolute',
              left: x - 7,
              top: y - 7,
              width: 14,
              height: 14,
            }}
            style={{
              background: index % 3 === 0 ? '#ffffff' : color,
              cornerRadius: 4,
            }}
          />
        );
      })}
    </>
  );
}

/** A word slammed across the screen at a combo milestone. */
export function Shout({ text, color }: { text: string; color: string }) {
  return (
    <View
      isUserInteractionEnabled={false}
      layout={{
        position: 'absolute',
        left: 0,
        right: 0,
        top: '36%',
        alignItems: 'center',
      }}
    >
      <Fly
        from={{ scale: 3.2, opacity: 0, rotate: -14 }}
        to={{ rotate: -5 }}
        duration={0.4}
        damping={0.55}
      >
        <Fly
          from={{}}
          to={{ opacity: 0, scale: 1.25 }}
          duration={0.4}
          delay={0.65}
        >
          <View
            style={{
              boxShadow: [{ offsetX: 0, offsetY: 0, blurRadius: 40, color }],
            }}
          >
            <Label fontSize={58}>{text}</Label>
          </View>
        </Fly>
      </Fly>
    </View>
  );
}
