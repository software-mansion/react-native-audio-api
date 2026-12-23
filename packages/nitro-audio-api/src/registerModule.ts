import { AudioApiError } from '../shared/src/errors';
import { registerAudioAPIModule } from '../shared/src/module';
import type { PermissionStatus } from '../shared/src/system/types';
import { AudioAPIInstaller } from './specs/AudioAPIInstaller.nitro';
import { AudioSystem } from './specs/AudioSystem.nitro';

const installer = new AudioAPIInstaller();
const system = new AudioSystem();

/**
 * Gives a rejection the `code` that React Native's rejections have; see
 * `AudioSystem`. On Android, Nitro's message has a stack trace around ours.
 */
async function withCode<T>(call: Promise<T>): Promise<T> {
  try {
    return await call;
  } catch (error) {
    const [, code, message] =
      /<(\w+)>([\s\S]*?)<\/\1>/.exec((error as Error).message) ?? [];
    throw code === undefined
      ? error
      : Object.assign(new Error(message), { code });
  }
}

/**
 * Nitro's map takes no `undefined` and no objects, so an image's `{ uri }`
 * becomes its URI.
 */
function flatten(options: object): Record<string, boolean | string | number> {
  return Object.fromEntries(
    Object.entries(options)
      .filter(([, value]) => value != null)
      .map(([key, value]) => [
        key,
        typeof value === 'object'
          ? (value as { uri: string }).uri
          : (value as boolean | string | number),
      ])
  );
}

registerAudioAPIModule({
  native: {
    install: () => installer.install(),
    getDevicePreferredSampleRate: () => system.getDevicePreferredSampleRate(),
    isFfmpegEnabled: () => system.isFfmpegEnabled(),

    setAudioSessionActivity: (enabled) =>
      withCode(system.setAudioSessionActivity(enabled)),
    setSystemOptions: (ios, android) => system.setSystemOptions(ios, android),
    disableSessionManagement: () => system.disableSessionManagement(),

    observeAudioInterruptions: (focusType, enabled) =>
      system.observeAudioInterruptions(focusType, enabled),
    observeRecordingInterruptions: (enabled) =>
      system.observeRecordingInterruptions(enabled),
    isRecordingInterrupted: () => system.isRecordingInterrupted(),
    activelyReclaimSession: (enabled) => system.activelyReclaimSession(enabled),
    observeVolumeChanges: (enabled) => system.observeVolumeChanges(enabled),
    getSystemVolume: () => system.getSystemVolume(),

    requestRecordingPermissions: () =>
      withCode(
        system.requestRecordingPermissions()
      ) as Promise<PermissionStatus>,
    checkRecordingPermissions: () =>
      withCode(system.checkRecordingPermissions()) as Promise<PermissionStatus>,
    requestNotificationPermissions: () =>
      withCode(
        system.requestNotificationPermissions()
      ) as Promise<PermissionStatus>,
    checkNotificationPermissions: () =>
      withCode(
        system.checkNotificationPermissions()
      ) as Promise<PermissionStatus>,

    getDevicesInfo: () => withCode(system.getDevicesInfo()),
    setInputDevice: (deviceId) =>
      withCode(system.setInputDevice(deviceId ?? undefined)),
    setCommunicationDevice: (device) =>
      withCode(system.setCommunicationDevice(device)),
    getCommunicationDevice: async () =>
      (await withCode(system.getCommunicationDevice())) ?? null,

    showNotification: (type, key, options) =>
      withCode(system.showNotification(type, key, flatten(options))),
    hideNotification: (key) => withCode(system.hideNotification(key)),

    readAndroidReleaseAssetBytesAsBase64: () =>
      Promise.reject(new AudioApiError('NitroUI does not bundle audio files.')),
  },
  // NitroUI's bundler loads images and fonts only, so no asset is ever audio.
  resolveAssetUri: () => undefined,
  isAndroidReleaseAssetName: () => false,
});
