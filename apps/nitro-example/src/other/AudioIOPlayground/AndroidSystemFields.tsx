import type {
  AndroidAudioMode,
  AndroidInputPreset,
  AndroidOutputProfile,
  CommunicationDevice,
} from 'nitro-audio-api';

import { Select } from '../../components';
import {
  ANDROID_INPUT_PRESETS,
  ANDROID_MODES,
  ANDROID_OUTPUT_PROFILES,
  AUDIO_FOCUS_TYPES,
  COMMUNICATION_DEVICES,
} from '../../utils/systemOptions';
import { type AndroidDraft, type FocusChoice, NO_FOCUS } from './systemPresets';
import { Field } from './ui';

/** The field is left out of `setSystemOptions`. */
const NOT_SET = 'not set';

type ModeChoice = AndroidAudioMode | typeof NOT_SET;
type DeviceChoice = CommunicationDevice | typeof NOT_SET;

function fromChoice<T extends string>(
  choice: T | typeof NOT_SET
): T | undefined {
  return choice === NOT_SET ? undefined : (choice as T);
}

interface AndroidSystemFieldsProps {
  settings: AndroidDraft;
  onChange: (settings: AndroidDraft) => void;
}

function AndroidSystemFields({ settings, onChange }: AndroidSystemFieldsProps) {
  return (
    <>
      <Field label="Focus">
        <Select<FocusChoice>
          value={settings.focus}
          options={[NO_FOCUS, ...AUDIO_FOCUS_TYPES]}
          onChange={(focus) => onChange({ ...settings, focus })}
        />
      </Field>
      <Field label="Mode">
        <Select<ModeChoice>
          value={settings.mode ?? NOT_SET}
          options={[NOT_SET, ...ANDROID_MODES]}
          onChange={(mode) =>
            onChange({ ...settings, mode: fromChoice<AndroidAudioMode>(mode) })
          }
        />
      </Field>
      <Field label="Device">
        <Select<DeviceChoice>
          value={settings.communicationDevice ?? NOT_SET}
          options={[NOT_SET, ...COMMUNICATION_DEVICES]}
          onChange={(device) =>
            onChange({
              ...settings,
              communicationDevice: fromChoice<CommunicationDevice>(device),
            })
          }
        />
      </Field>
      <Field label="Input">
        <Select<AndroidInputPreset>
          value={settings.androidInputPreset}
          options={ANDROID_INPUT_PRESETS}
          onChange={(androidInputPreset) =>
            onChange({ ...settings, androidInputPreset })
          }
        />
      </Field>
      <Field label="Output">
        <Select<AndroidOutputProfile>
          value={settings.androidOutputProfile}
          options={ANDROID_OUTPUT_PROFILES}
          onChange={(androidOutputProfile) =>
            onChange({ ...settings, androidOutputProfile })
          }
        />
      </Field>
    </>
  );
}

export default AndroidSystemFields;
