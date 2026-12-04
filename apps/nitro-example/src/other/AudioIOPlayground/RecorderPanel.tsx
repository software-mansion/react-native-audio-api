import { Call, CallButton, Section, StatusText } from './ui';
import { RECORDER_CALLS, useRecorder } from './useRecorder';

interface RecorderPanelProps {
  recorder: ReturnType<typeof useRecorder>;
}

function RecorderPanel({
  recorder: { status, level, options, start, pause, resume, stop },
}: RecorderPanelProps) {
  return (
    <Section title="Recorder">
      <StatusText text={status} />
      <Call text={RECORDER_CALLS.status} />
      <StatusText text={level} />
      <Call text={RECORDER_CALLS.level} />
      <CallButton title="Record" call={RECORDER_CALLS.start} onPress={start} />
      <CallButton title="Pause" call={RECORDER_CALLS.pause} onPress={pause} />
      <CallButton
        title="Resume"
        call={RECORDER_CALLS.resume}
        onPress={resume}
      />
      <CallButton title="Stop" call={RECORDER_CALLS.stop} onPress={stop} />
      <StatusText text={JSON.stringify(options)} />
      <Call text={RECORDER_CALLS.options} />
    </Section>
  );
}

export default RecorderPanel;
