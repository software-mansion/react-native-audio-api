import { registerAudioAPIModule } from '../module';
import { notSupportedOnWeb } from '../web-core/NotSupportedOnWeb.web';

const noop = () => {};
const rejectNotSupported = (name: string) => () =>
  Promise.reject(notSupportedOnWeb(name));
const throwNotSupported = (name: string) => () => {
  throw notSupportedOnWeb(name);
};

const PLAYBACK_NOTIFICATION_KEY = 'playback';

// Mobile-only calls (no browser counterpart) are no-ops, so shared code runs
// unchanged on web. Calls a browser API could implement throw (or reject)
// NotSupportedError until it does; each names that API. Calls that must return
// a value with no browser counterpart throw too: any value would be made up.
registerAudioAPIModule({
  native: {
    install: () => true,
    // Web: `new AudioContext().sampleRate` is the output's preferred rate.
    getDevicePreferredSampleRate: throwNotSupported(
      'AudioManager.getDevicePreferredSampleRate'
    ),
    isFfmpegEnabled: () => true,
    setAudioSessionActivity: () => Promise.resolve(),
    setSystemOptions: noop,
    disableSessionManagement: noop,
    observeAudioInterruptions: noop,
    observeRecordingInterruptions: noop,
    isRecordingInterrupted: () => false,
    activelyReclaimSession: noop,
    observeVolumeChanges: noop,
    // No browser API exposes the system volume; any number would be made up.
    getSystemVolume: throwNotSupported('AudioManager.getSystemVolume'),
    // Web: `navigator.mediaDevices.getUserMedia({ audio: true })` prompts.
    requestRecordingPermissions: rejectNotSupported(
      'AudioManager.requestRecordingPermissions'
    ),
    // Web: `navigator.permissions.query({ name: 'microphone' })`.
    checkRecordingPermissions: rejectNotSupported(
      'AudioManager.checkRecordingPermissions'
    ),
    // Media Session needs no permission, so there is no status to report.
    requestNotificationPermissions: rejectNotSupported(
      'AudioManager.requestNotificationPermissions'
    ),
    checkNotificationPermissions: rejectNotSupported(
      'AudioManager.checkNotificationPermissions'
    ),
    // Web: `navigator.mediaDevices.enumerateDevices()`.
    getDevicesInfo: rejectNotSupported('AudioManager.getDevicesInfo'),
    // Web: `getUserMedia({ audio: { deviceId } })` for the recorder's stream.
    setInputDevice: rejectNotSupported('AudioManager.setInputDevice'),
    // Web: `AudioContext.setSinkId()` picks the output device.
    setCommunicationDevice: rejectNotSupported(
      'AudioManager.setCommunicationDevice'
    ),
    // Web: `AudioContext.sinkId` with `enumerateDevices()` for its details.
    getCommunicationDevice: rejectNotSupported(
      'AudioManager.getCommunicationDevice'
    ),
    // Web: `navigator.mediaSession` (metadata, position state, action
    // handlers) for playback. Recording has none: the browser shows its own
    // microphone indicator.
    showNotification: (type) =>
      type === 'playback'
        ? Promise.reject(notSupportedOnWeb('PlaybackNotificationManager'))
        : Promise.resolve(),
    hideNotification: (key) =>
      key === PLAYBACK_NOTIFICATION_KEY
        ? Promise.reject(notSupportedOnWeb('PlaybackNotificationManager'))
        : Promise.resolve(),
    // Unreachable: `isAndroidReleaseAssetName` is false on web.
    readAndroidReleaseAssetBytesAsBase64: rejectNotSupported(
      'readAndroidReleaseAssetBytesAsBase64'
    ),
  },
  resolveAssetUri: () => undefined,
  isAndroidReleaseAssetName: () => false,
});
