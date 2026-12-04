import { memo, useRef } from 'react';
import type { FC, MutableRefObject } from 'react';
import { View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import type { PlayingInstruments } from '../../utils/usePlayer';
import { buttonRadius, getRingRadius, numBeats } from './constants';
import type { SequencerGeometry } from './constants';
import instruments from './instruments';
import { useAnimationFrame } from './useAnimationFrame';

const playheadColor = 'rgba(238, 240, 255, 0.3)';
const playheadWidth = 2;
const playheadOvershoot = 10;
const hitGlowRadius = 18;
const hitDotRadius = buttonRadius * 1.35;

/** One object for every render: a new one would reset what the loop set. */
const hiddenUntilHit = { opacity: 0 };

interface NotesHighlightProps {
  geometry: SequencerGeometry;
  progress: MutableRefObject<number>;
  playingStep: MutableRefObject<number>;
  playingInstruments: MutableRefObject<PlayingInstruments>;
}

interface DiscProps {
  centreX: number;
  centreY: number;
  radius: number;
  color: string;
}

const Disc: FC<DiscProps> = ({ centreX, centreY, radius, color }) => (
  <View
    layout={{
      position: 'absolute',
      left: centreX - radius,
      top: centreY - radius,
      width: radius * 2,
      height: radius * 2,
    }}
    style={{ cornerRadius: radius, background: color }}
  />
);

/**
 * The playhead spoke, sweeping smoothly between steps, plus a hit highlight on
 * every instrument that sounds on the current step: a soft glow and a slightly
 * larger dot.
 *
 * Both are drawn pointing up inside a square that turns around the sequencer's
 * centre, so a frame is one rotation per square and never a layout pass.
 */
const NotesHighlight: FC<NotesHighlightProps> = ({
  geometry,
  progress,
  playingStep,
  playingInstruments,
}) => {
  const { size, cPoint, centerDiscRadius, maxSize } = geometry;
  const playheadOuterRadius = maxSize / 2 + playheadOvershoot;

  const spokeHand = useRef<ViewRef>(null);
  const stepHand = useRef<ViewRef>(null);
  const hits = useRef<(ViewRef | null)[]>([]);
  const shownStep = useRef(-1);
  const shownHits = useRef<PlayingInstruments | null>(null);

  useAnimationFrame(() => {
    spokeHand.current?.setRotation(progress.current * 360);

    const step = Math.max(0, playingStep.current);
    if (step !== shownStep.current) {
      shownStep.current = step;
      stepHand.current?.setRotation((step / numBeats) * 360);
    }

    const playing = playingInstruments.current;
    if (playing !== shownHits.current) {
      shownHits.current = playing;
      instruments.forEach((instrument, index) => {
        const hit = hits.current[index];
        if (hit) {
          hit.opacity = playing[instrument.name] ? 1 : 0;
        }
      });
    }
  });

  const handLayout = {
    position: 'absolute',
    left: 0,
    top: 0,
    width: size,
    height: size,
  } as const;

  return (
    <>
      <View
        ref={spokeHand}
        isUserInteractionEnabled={false}
        layout={handLayout}
      >
        <View
          layout={{
            position: 'absolute',
            left: cPoint.x - playheadWidth / 2,
            top: cPoint.y - playheadOuterRadius,
            width: playheadWidth,
            height: playheadOuterRadius - centerDiscRadius,
          }}
          style={{ cornerRadius: playheadWidth / 2, background: playheadColor }}
        />
      </View>
      <View ref={stepHand} isUserInteractionEnabled={false} layout={handLayout}>
        {instruments.map((instrument, index) => {
          const centreY = cPoint.y - getRingRadius(geometry, instrument);

          return (
            <View
              key={instrument.name}
              ref={(view) => {
                hits.current[index] = view;
              }}
              layout={handLayout}
              style={hiddenUntilHit}
            >
              <Disc
                centreX={cPoint.x}
                centreY={centreY}
                radius={hitGlowRadius}
                color={`${instrument.color}59`}
              />
              <Disc
                centreX={cPoint.x}
                centreY={centreY}
                radius={hitDotRadius}
                color={instrument.color}
              />
            </View>
          );
        })}
      </View>
    </>
  );
};

export default memo(NotesHighlight);
