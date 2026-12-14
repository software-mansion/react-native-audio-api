import { registerAudioAPIModule } from './module';
import { notSupportedOnWeb } from './web-core/NotSupportedOnWeb.web';

const noop = () => {};
const rejectNotSupported = (name: string) => () =>
  Promise.reject(notSupportedOnWeb(name));
const throwNotSupported = (name: string) => () => {
  throw notSupportedOnWeb(name);
};

// The browser owns the audio session, devices, permissions and has no system
// notifications. Calls that would report a made-up value or claim to have acted
// throw (or reject) NotSupportedError. Session and observation setup calls and
// hiding a notification are no-ops: shared setup and cleanup code (including
// useSystemVolume) calls them on every platform.
registerAudioAPIModule({
  native: {
    install: () => true,
    getDevicePreferredSampleRate: throwNotSupported(
      'AudioManager.getDevicePreferredSampleRate'
    ),
    isFfmpegEnabled: () => true,
    setAudioSessionActivity: () => Promise.resolve(),
    setSystemOptions: noop,
    disableSessionManagement: noop,
    observeAudioInterruptions: noop,
    activelyReclaimSession: noop,
    observeVolumeChanges: noop,
    getSystemVolume: throwNotSupported('AudioManager.getSystemVolume'),
    requestRecordingPermissions: rejectNotSupported(
      'AudioManager.requestRecordingPermissions'
    ),
    checkRecordingPermissions: rejectNotSupported(
      'AudioManager.checkRecordingPermissions'
    ),
    requestNotificationPermissions: rejectNotSupported(
      'AudioManager.requestNotificationPermissions'
    ),
    checkNotificationPermissions: rejectNotSupported(
      'AudioManager.checkNotificationPermissions'
    ),
    getDevicesInfo: rejectNotSupported('AudioManager.getDevicesInfo'),
    setInputDevice: rejectNotSupported('AudioManager.setInputDevice'),
    setCommunicationDevice: rejectNotSupported(
      'AudioManager.setCommunicationDevice'
    ),
    getCommunicationDevice: rejectNotSupported(
      'AudioManager.getCommunicationDevice'
    ),
    showNotification: (type) =>
      Promise.reject(
        notSupportedOnWeb(
          type === 'playback'
            ? 'PlaybackNotificationManager'
            : 'RecordingNotificationManager'
        )
      ),
    hideNotification: () => Promise.resolve(),
    readAndroidReleaseAssetBytesAsBase64: rejectNotSupported(
      'readAndroidReleaseAssetBytesAsBase64'
    ),
  },
  resolveAssetUri: () => undefined,
  isAndroidReleaseAssetName: () => false,
});
