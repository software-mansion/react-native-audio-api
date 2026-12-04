import { useState } from 'react';
import { ScrollView, ScrollViewContent } from 'nitro-ui-renderer';

import { Container } from '../../components';
import { layout } from '../../styles';
import DevicePanel from './DevicePanel';
import { logToConsole } from './log';
import PlaybackPanel from './PlaybackPanel';
import RecorderPanel from './RecorderPanel';
import SystemPanel from './SystemPanel';
import { usePlayback } from './usePlayback';
import { useRecorder } from './useRecorder';
import { useSystemEventLog } from './useSystemEventLog';

function AudioIOPlayground() {
  const [lastTakePath, setLastTakePath] = useState<string | null>(null);
  useSystemEventLog(logToConsole);
  // Owned here, not in their panels, because the System panel recreates them.
  const recorder = useRecorder(logToConsole, setLastTakePath);
  const playback = usePlayback(logToConsole, lastTakePath);

  return (
    <Container disablePadding>
      <ScrollView contentInsetAdjustmentBehavior="never">
        <ScrollViewContent
          layout={{
            gap: 12,
            paddingHorizontal: layout.screenPadding,
            paddingBottom: 32,
          }}
        >
          <SystemPanel
            log={logToConsole}
            onRecreateRecorder={recorder.recreate}
            onRecreateContext={playback.recreate}
          />
          <RecorderPanel recorder={recorder} />
          <PlaybackPanel playback={playback} lastTakePath={lastTakePath} />
          <DevicePanel log={logToConsole} />
        </ScrollViewContent>
      </ScrollView>
    </Container>
  );
}

export default AudioIOPlayground;
