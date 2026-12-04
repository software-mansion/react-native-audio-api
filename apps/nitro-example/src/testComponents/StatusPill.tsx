import { Text, View } from 'nitro-ui-renderer';

import { colors } from '../styles';
import { statusPillBackgroundColors } from './statusStyles';
import type { ScenarioStatus } from './types';

const pillHeight = 24;

function StatusPill({ status }: { status: ScenarioStatus }) {
  return (
    <View
      layout={{
        height: pillHeight,
        paddingHorizontal: 10,
        justifyContent: 'center',
      }}
      style={{
        cornerRadius: pillHeight / 2,
        background: statusPillBackgroundColors[status],
      }}
    >
      <Text color={colors.onAccent} fontSize={11} fontWeight="bold">
        {status.toUpperCase()}
      </Text>
    </View>
  );
}

export default StatusPill;
