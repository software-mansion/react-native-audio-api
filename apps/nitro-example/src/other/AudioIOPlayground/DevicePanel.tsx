import { Platform } from 'nitro-ui-core';

import { Select } from '../../components';
import type { Log } from './log';
import { Call, CallButton, Field, Section, StatusText } from './ui';
import { DEVICE_CALLS, useDevices } from './useDevices';

function DevicePanel({ log }: { log: Log }) {
  const {
    currentInputs,
    currentOutputs,
    availableOutputs,
    inputOptions,
    selectedInputLabel,
    selectInput,
    refresh,
  } = useDevices(log);

  return (
    <Section title="Devices">
      <Call text={DEVICE_CALLS.read} />
      <StatusText text={`currentInputs: ${currentInputs}`} />
      <StatusText text={`currentOutputs: ${currentOutputs}`} />
      {Platform.OS === 'android' && (
        <StatusText text={`availableOutputs: ${availableOutputs}`} />
      )}
      <Field label="Input">
        <Select
          value={selectedInputLabel}
          options={inputOptions}
          onChange={selectInput}
        />
      </Field>
      <Call text={DEVICE_CALLS.setInput} />
      {Platform.OS === 'ios' && (
        <CallButton
          title="Output route"
          call="none yet: AVAudioSession has no output setter; stands in for AVRoutePickerView"
          disabled
          onPress={() => {}}
        />
      )}
      <CallButton
        title="Refresh"
        call={DEVICE_CALLS.refresh}
        onPress={refresh}
      />
    </Section>
  );
}

export default DevicePanel;
