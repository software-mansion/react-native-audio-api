import { useEffect, useState } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { audioRecorder as Recorder } from '../../singletons';
import { colors } from '../../styles';
import { formatClock } from '../../utils/formatClock';
import { RecordingState } from './types';

const refreshIntervalMs = 50;
const fontSize = 64;
/**
 * Width shares of `mm:ss` and `.cc`. NitroUI text has no tabular digits, so the
 * two parts meet at a fixed point instead of being centred as one string, which
 * would shake as the digits change width.
 */
const clockShare = 1.9;
const centisecondsShare = 1;

interface RecordingTimerProps {
  state: RecordingState;
}

/** Elapsed recording time as `mm:ss` with dimmed centiseconds. */
function RecordingTimer({ state }: RecordingTimerProps) {
  const [elapsed, setElapsed] = useState(0);
  const isActive =
    state === RecordingState.Recording || state === RecordingState.Paused;

  useEffect(() => {
    if (!isActive) {
      setElapsed(0);
      return;
    }

    setElapsed(Recorder.getCurrentDuration());
    const interval = setInterval(
      () => setElapsed(Recorder.getCurrentDuration()),
      refreshIntervalMs
    );
    return () => clearInterval(interval);
  }, [isActive]);

  const centiseconds = String(Math.floor((elapsed % 1) * 100)).padStart(2, '0');

  return (
    <View layout={{ flexDirection: 'row', alignItems: 'center' }}>
      <Text
        fontSize={fontSize}
        color={colors.textPrimary}
        textAlign="end"
        numberOfLines={1}
        layout={{ flex: clockShare }}
      >
        {formatClock(elapsed, true)}
      </Text>
      <Text
        fontSize={fontSize}
        color={colors.textMuted}
        numberOfLines={1}
        layout={{ flex: centisecondsShare }}
      >
        {`.${centiseconds}`}
      </Text>
    </View>
  );
}

export default RecordingTimer;
