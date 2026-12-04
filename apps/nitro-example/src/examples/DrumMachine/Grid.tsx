import { Fragment, memo } from 'react';
import type { FC } from 'react';
import { View } from 'nitro-ui-renderer';

import { numBeats, inactiveStepRadius, getRingRadius } from './constants';
import type { SequencerGeometry } from './constants';
import { getAngle, getPointCX, getPointCY } from './skiUtils';
import type { Instrument } from './types';
import instruments from './instruments';

const ringColor = 'rgba(238, 240, 255, 0.12)';
const inactiveStepColor = 'rgba(238, 240, 255, 0.14)';
const ringWidth = 1;

const steps = Array(numBeats).fill(0);

interface GridProps {
  geometry: SequencerGeometry;
}

/**
 * The static part of the sequencer: one ring per instrument with a faint dot
 * per step.
 */
const Grid: FC<GridProps> = ({ geometry }) => {
  const { cPoint } = geometry;

  const renderStep = (instrument: Instrument, index: number) => {
    const angle = getAngle(index, numBeats);
    const radius = getRingRadius(geometry, instrument);

    return (
      <View
        key={`${instrument.name}-${index}`}
        layout={{
          position: 'absolute',
          left: getPointCX(angle, radius, cPoint.x) - inactiveStepRadius,
          top: getPointCY(angle, radius, cPoint.y) - inactiveStepRadius,
          width: inactiveStepRadius * 2,
          height: inactiveStepRadius * 2,
        }}
        style={{
          cornerRadius: inactiveStepRadius,
          background: inactiveStepColor,
        }}
      />
    );
  };

  return (
    <>
      {instruments.map((instrument) => {
        const radius = getRingRadius(geometry, instrument);

        return (
          <Fragment key={instrument.name}>
            <View
              layout={{
                position: 'absolute',
                left: cPoint.x - radius,
                top: cPoint.y - radius,
                width: radius * 2,
                height: radius * 2,
                borderWidth: ringWidth,
              }}
              style={{ cornerRadius: radius, borderColor: ringColor }}
            />
            {steps.map((_, index) => renderStep(instrument, index))}
          </Fragment>
        );
      })}
    </>
  );
};

export default memo(Grid);
