// Typed against the native Spec so a method added there must be mocked here too.
import type { Spec } from './NativeAudioAPIModule';

const mockAsync =
  <T>(value: T) =>
  () =>
    Promise.resolve(value);
const mockSync =
  <T>(value: T) =>
  () =>
    value;

const NativeAudioAPIModule: Spec = {
  install: mockSync(true),
  getDevicePreferredSampleRate: mockSync(0),
  isFfmpegEnabled: mockSync(true),
  setAudioSessionActivity: mockAsync(undefined),
  setSystemOptions: mockSync({}),
  disableSessionManagement: mockSync({}),
  observeAudioInterruptions: mockSync({}),
  activelyReclaimSession: mockSync({}),
  observeVolumeChanges: mockSync({}),
  getSystemVolume: mockSync(1),
  requestRecordingPermissions: mockAsync('Granted'),
  checkRecordingPermissions: mockAsync('Granted'),
  requestNotificationPermissions: mockAsync('Granted'),
  checkNotificationPermissions: mockAsync('Granted'),
  getDevicesInfo: mockAsync({
    availableInputs: [],
    availableOutputs: [],
    currentInputs: [],
    currentOutputs: [],
  }),
  setInputDevice: mockAsync(undefined),
  setCommunicationDevice: mockAsync(undefined),
  getCommunicationDevice: mockAsync(null),
  showNotification: mockAsync({ success: true }),
  hideNotification: mockAsync({ success: true }),
  isNotificationActive: mockAsync(false),
  readAndroidReleaseAssetBytesAsBase64: () =>
    Promise.reject(
      new Error('readAndroidReleaseAssetBytesAsBase64 is not supported on web')
    ),
};

export { NativeAudioAPIModule };
