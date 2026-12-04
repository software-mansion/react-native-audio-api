import { memo } from 'react';
import type { FC } from 'react';
import { View } from 'nitro-ui-renderer';

import { colors } from '../../styles';
import type { SequencerGeometry } from './constants';

interface CenterDiscProps {
  geometry: SequencerGeometry;
}

/**
 * Masks the pattern polygons in the middle so the tempo readout sits on a clean
 * background.
 */
const CenterDisc: FC<CenterDiscProps> = ({
  geometry: { cPoint, centerDiscRadius },
}) => (
  <View
    isUserInteractionEnabled={false}
    layout={{
      position: 'absolute',
      left: cPoint.x - centerDiscRadius,
      top: cPoint.y - centerDiscRadius,
      width: centerDiscRadius * 2,
      height: centerDiscRadius * 2,
    }}
    style={{ cornerRadius: centerDiscRadius, background: colors.background }}
  />
);

export default memo(CenterDisc);
