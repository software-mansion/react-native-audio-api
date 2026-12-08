import { memo } from 'react';
import type { FC } from 'react';
import { View } from 'nitro-ui-renderer';

import { useTap } from '../../ui/gestures';
import { buttonRadius, getRingRadius, numBeats } from './constants';
import type { SequencerGeometry } from './constants';
import instruments from './instruments';
import { getAngle, getPointCX, getPointCY } from './skiUtils';

const touchRadius = buttonRadius * 2;

interface StepTargetProps {
  cX: number;
  cY: number;
  onTap: () => void;
}

const StepTarget: FC<StepTargetProps> = ({ cX, cY, onTap }) => {
  const gestures = useTap(onTap);

  return (
    <View
      gestureRecognizers={gestures}
      layout={{
        position: 'absolute',
        left: cX - touchRadius,
        top: cY - touchRadius,
        width: touchRadius * 2,
        height: touchRadius * 2,
      }}
    />
  );
};

interface StepTargetsProps {
  geometry: SequencerGeometry;
  onPatternChange: (pattern: number, stepIdx: number) => void;
}

/**
 * An invisible tap target over every step. A NitroUI recognizer reports no
 * touch position, so each step has its own instead of one recognizer over the
 * whole sequencer hit-testing the steps.
 */
const StepTargets: FC<StepTargetsProps> = ({ geometry, onPatternChange }) => (
  <>
    {instruments.map((instrument, patternIdx) =>
      Array.from({ length: numBeats }, (_, stepIdx) => {
        const angle = getAngle(stepIdx, numBeats);
        const radius = getRingRadius(geometry, instrument);

        return (
          <StepTarget
            key={`${instrument.name}-${stepIdx}`}
            cX={getPointCX(angle, radius, geometry.cPoint.x)}
            cY={getPointCY(angle, radius, geometry.cPoint.y)}
            onTap={() => onPatternChange(patternIdx, stepIdx)}
          />
        );
      })
    )}
  </>
);

export default memo(StepTargets);
