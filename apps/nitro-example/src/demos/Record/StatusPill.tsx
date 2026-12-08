import { Text, View } from 'nitro-ui-renderer';

import { colors } from '../../styles';
import { RecordingState } from './types';

interface StatusPillProps {
  state: RecordingState;
  isInterrupted: boolean;
}

const statusLabels: Partial<Record<RecordingState, string>> = {
  [RecordingState.Recording]: 'Recording',
  [RecordingState.Paused]: 'Paused',
  [RecordingState.Saving]: 'Saving',
};

/**
 * What the recorder is doing, as a capsule above the lane: red with a dot while
 * recording. Idle keeps the space empty so nothing shifts on start.
 */
function StatusPill({ state, isInterrupted }: StatusPillProps) {
  const label = isInterrupted ? 'Interrupted' : statusLabels[state];
  const isLive = state === RecordingState.Recording && !isInterrupted;

  return (
    <View
      layout={{ height: 30, alignItems: 'center', justifyContent: 'center' }}
    >
      {label && (
        <View
          layout={{
            flexDirection: 'row',
            alignItems: 'center',
            gap: 7,
            paddingHorizontal: 12,
            paddingVertical: 6,
          }}
          style={{
            cornerRadius: 15,
            background: isLive ? 'rgba(255, 119, 116, 0.14)' : colors.track,
          }}
        >
          {isLive && (
            <View
              layout={{ width: 8, height: 8 }}
              style={{ cornerRadius: 4, background: colors.accent }}
            />
          )}
          <Text
            fontSize={13}
            fontWeight="semibold"
            color={isLive ? colors.accent : colors.textSecondary}
          >
            {label}
          </Text>
        </View>
      )}
    </View>
  );
}

export default StatusPill;
