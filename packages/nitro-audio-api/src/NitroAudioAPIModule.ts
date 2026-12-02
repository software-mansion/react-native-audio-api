// Registers NitroUI's AudioAPIModule with the shared core, which installs the JSI bindings.
import { registerAudioAPIModule } from '../shared/src/AudioAPIModule';
import type {
  AudioAPINativeModule,
  NotificationOptions,
} from '../shared/src/AudioAPIModule';
import { AudioAPIInstaller } from './specs/AudioAPIInstaller.nitro';
import { AudioSystem } from './specs/AudioSystem.nitro';

const installer = new AudioAPIInstaller();
const system = new AudioSystem();

/**
 * Nitro passes notification options as a flat map. NitroUI has no image asset system for
 * notifications, so a `{ uri }` source passes its URI, and undefined entries are left out.
 */
function flatten(options: NotificationOptions): Record<string, string | number | boolean> {
  const flat: Record<string, string | number | boolean> = {};
  for (const [key, value] of Object.entries(options as Record<string, unknown>)) {
    if (typeof value === 'object' && value !== null && 'uri' in value) {
      flat[key] = String((value).uri);
    } else if (value !== undefined) {
      flat[key] = value as string | number | boolean;
    }
  }
  return flat;
}

const native: AudioAPINativeModule = {
  install: () => installer.install(),
  getDevicePreferredSampleRate: () => system.getDevicePreferredSampleRate(),
  isFfmpegEnabled: () => system.isFfmpegEnabled(),

  setAudioSessionActivity: (enabled) => system.setAudioSessionActivity(enabled),
  setSystemOptions: (ios, android) =>
    system.setSystemOptions(ios, android),
  disableSessionManagement: () => system.disableSessionManagement(),

  observeAudioInterruptions: (focusType, enabled) =>
    system.observeAudioInterruptions(focusType, enabled),
  activelyReclaimSession: (enabled) => system.activelyReclaimSession(enabled),
  observeVolumeChanges: (enabled) => system.observeVolumeChanges(enabled),
  getSystemVolume: () => system.getSystemVolume(),

  requestRecordingPermissions: () => system.requestRecordingPermissions(),
  checkRecordingPermissions: () => system.checkRecordingPermissions(),
  requestNotificationPermissions: () => system.requestNotificationPermissions(),
  checkNotificationPermissions: () => system.checkNotificationPermissions(),

  getDevicesInfo: () => system.getDevicesInfo(),
  setInputDevice: (deviceId) => system.setInputDevice(deviceId ?? undefined),
  setCommunicationDevice: (device) => system.setCommunicationDevice(device),
  getCommunicationDevice: async () => (await system.getCommunicationDevice()) ?? null,

  showNotification: (type, key, options) => system.showNotification(type, key, flatten(options)),
  hideNotification: (key) => system.hideNotification(key),
  isNotificationActive: (key) => system.isNotificationActive(key),
  // Never called: `isBundledAsset` is always false here.
  readAndroidReleaseAssetBytesAsBase64: () =>
    Promise.reject(new Error('nitro-audio-api has no bundled audio assets.')),
};

registerAudioAPIModule({
  native,
  // NitroUI's bundler does not load audio files as assets.
  resolveAssetUri: () => undefined,
  isBundledAsset: () => false,
});
