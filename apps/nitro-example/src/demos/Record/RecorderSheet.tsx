import { View } from 'nitro-ui-renderer';

import { ControlsSheet } from '../../components';
import RecordControls from './RecordControls';
import RecordingLane from './RecordingLane';
import RecordingTimer from './RecordingTimer';
import StatusPill from './StatusPill';
import { RecordingState } from './types';

interface RecorderSheetProps {
  state: RecordingState;
  isInterrupted: boolean;
  onRecordPress: () => void;
  onPausePress: () => void;
  onCoveredHeightChange: (height: number) => void;
}

/** The Recorder's always-visible sheet: the live take and its controls. */
function RecorderSheet({
  state,
  isInterrupted,
  onRecordPress,
  onPausePress,
  onCoveredHeightChange,
}: RecorderSheetProps) {
  return (
    <ControlsSheet onCoveredHeightChange={onCoveredHeightChange}>
      {/* On top of the sheet's own 16 pt padding. */}
      <View layout={{ paddingHorizontal: 4, paddingBottom: 4, gap: 14 }}>
        <StatusPill state={state} isInterrupted={isInterrupted} />
        <RecordingLane state={state} isInterrupted={isInterrupted} />
        <RecordingTimer state={state} />
        <RecordControls
          state={state}
          onRecordPress={onRecordPress}
          onPausePress={onPausePress}
        />
      </View>
    </ControlsSheet>
  );
}

export default RecorderSheet;
