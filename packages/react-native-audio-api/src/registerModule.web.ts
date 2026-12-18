import { registerAudioAPIModule } from './module';

const mockAsync =
  <T>(value: T) =>
  () =>
    Promise.resolve(value);
const mockSync =
  <T>(value: T) =>
  () =>
    value;

// The browser has no audio session, devices or notifications to manage, and it
// asks for the microphone itself when `getUserMedia` first runs.
registerAudioAPIModule({
  native: {
    install: mockSync(true),
    getDevicePreferredSampleRate: mockSync(44100),
    isFfmpegEnabled: mockSync(true),
    setAudioSessionActivity: mockAsync(undefined),
    setSystemOptions: mockSync({}),
    disableSessionManagement: mockSync({}),
    observeAudioInterruptions: mockSync({}),
    observeRecordingInterruptions: mockSync({}),
    isRecordingInterrupted: mockSync(false),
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
    showNotification: mockAsync(undefined),
    hideNotification: mockAsync(undefined),
    readAndroidReleaseAssetBytesAsBase64: () =>
      Promise.reject(
        new Error(
          'readAndroidReleaseAssetBytesAsBase64 is not supported on web'
        )
      ),
  },
  resolveAssetUri: () => undefined,
  isAndroidReleaseAssetName: () => false,
});
