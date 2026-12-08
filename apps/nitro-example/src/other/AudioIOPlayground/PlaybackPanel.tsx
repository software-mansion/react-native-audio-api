import { useState } from 'react';

import { Select } from '../../components';
import {
  Call,
  CallButton,
  Field,
  LabeledSwitch,
  Section,
  StatusText,
} from './ui';
import {
  PLAYBACK_CALLS,
  PLAYBACK_SOURCE_NAMES,
  type PlaybackSourceName,
  usePlayback,
} from './usePlayback';

interface PlaybackPanelProps {
  playback: ReturnType<typeof usePlayback>;
  lastTakePath: string | null;
}

function fileName(path: string): string {
  return path.split('/').pop() ?? path;
}

function PlaybackPanel({
  playback: { status, options, play, pause, resume, stop },
  lastTakePath,
}: PlaybackPanelProps) {
  const [sourceName, setSourceName] =
    useState<PlaybackSourceName>('Music sample');
  const [loop, setLoop] = useState(false);

  return (
    <Section title="Playback">
      <StatusText text={status} />
      <Call text={PLAYBACK_CALLS.status} />
      <StatusText
        text={`last take: ${lastTakePath ? fileName(lastTakePath) : 'none'}`}
      />
      <Field label="Source">
        <Select
          value={sourceName}
          options={PLAYBACK_SOURCE_NAMES}
          onChange={setSourceName}
        />
      </Field>
      <LabeledSwitch label="Loop" value={loop} onValueChange={setLoop} />
      <CallButton
        title="Play"
        call={PLAYBACK_CALLS.play}
        onPress={() => play(sourceName, loop)}
      />
      <CallButton title="Pause" call={PLAYBACK_CALLS.pause} onPress={pause} />
      <CallButton
        title="Resume"
        call={PLAYBACK_CALLS.resume}
        onPress={resume}
      />
      <CallButton title="Stop" call={PLAYBACK_CALLS.stop} onPress={stop} />
      <StatusText text={JSON.stringify(options)} />
      <Call text={PLAYBACK_CALLS.options} />
    </Section>
  );
}

export default PlaybackPanel;
