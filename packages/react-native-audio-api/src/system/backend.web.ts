import type { IAudioEventEmitter, IAudioManager } from '../jsi-interfaces';

const resolvesWith =
  <T>(value: T) =>
  () =>
    Promise.resolve(value);
const doNothing = () => {};

/**
 * The web's system backend: the browser has no audio session, devices or
 * notifications to manage, so every call succeeds without doing anything.
 */
export const audioManager: IAudioManager = {
  getDevicePreferredSampleRate: () => 44100,
  getSystemVolume: () => 1,

  setAudioSessionActivity: resolvesWith(undefined),
  setSystemOptions: doNothing,
  disableSessionManagement: doNothing,

  observeAudioInterruptions: doNothing,
  activelyReclaimSession: doNothing,
  observeVolumeChanges: doNothing,

  getDevicesInfo: resolvesWith({
    availableInputs: [],
    availableOutputs: [],
    currentInputs: [],
    currentOutputs: [],
  }),
  setInputDevice: resolvesWith(undefined),
  setCommunicationDevice: resolvesWith(undefined),
  getCommunicationDevice: resolvesWith(null),

  showNotification: resolvesWith(undefined),
  hideNotification: resolvesWith(undefined),
  isNotificationActive: resolvesWith(false),
};

/** No system events are ever sent on the web. */
export const audioEventEmitter: IAudioEventEmitter = {
  addAudioEventListener: () => '',
  removeAudioEventListener: doNothing,
};
