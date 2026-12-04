import { Text, View } from 'nitro-ui-renderer';

import { colors } from '../styles';
import { statusTextColors } from './statusStyles';
import type { StepItem } from './types';

export interface StepRowProps {
  step: StepItem;
}

function StepRow({ step }: StepRowProps) {
  return (
    <View layout={{ gap: 6 }}>
      <View layout={{ alignItems: 'center', flexDirection: 'row', gap: 12 }}>
        <Text
          color={statusTextColors[step.status]}
          fontSize={11}
          fontWeight="bold"
          layout={{ minWidth: 44 }}
        >
          {step.status.toUpperCase()}
        </Text>
        <Text color={colors.textPrimary} fontSize={13} layout={{ flex: 1 }}>
          {step.message}
        </Text>
      </View>
      {step.details ? (
        <Text
          color={colors.textSecondary}
          fontSize={12}
          lineHeight={17}
          layout={{ paddingLeft: 56 }}
        >
          {step.details}
        </Text>
      ) : null}
    </View>
  );
}

export default StepRow;
