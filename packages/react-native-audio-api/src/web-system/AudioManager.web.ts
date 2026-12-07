/* eslint-disable @typescript-eslint/no-unused-vars */

import type { AudioEventSubscription } from '../events';
import type { SystemEventCallback, SystemEventName } from '../events/types';
import type {
  AudioDeviceInfo,
  AudioDevicesInfo,
  IAudioManager,
  PermissionStatus,
} from '../system/types';
import { notSupportedOnWeb } from '../web-core/NotSupportedOnWeb.web';

const notSupported = <T>(method: string): Promise<T> =>
  Promise.reject(notSupportedOnWeb(`AudioManager.${method}`));

/**
 * The browser owns the audio session, devices and permissions, so there is
 * nothing here to read or change. Calls that would report a made-up value or
 * claim to have acted reject (or throw) NotSupportedError. Session and
 * observation setup calls are no-ops: they configure something web does not
 * have, and shared setup code (including useSystemVolume) calls them on every
 * platform.
 */
class AudioManager implements IAudioManager {
  getDevicePreferredSampleRate(): number {
    throw notSupportedOnWeb('AudioManager.getDevicePreferredSampleRate');
  }

  getSystemVolume(): number {
    throw notSupportedOnWeb('AudioManager.getSystemVolume');
  }

  setAudioSessionActivity(_enabled: boolean): Promise<void> {
    return Promise.resolve();
  }

  setSystemOptions(): void {}

  disableSessionManagement(): void {}

  observeAudioInterruptions(): void {}

  activelyReclaimSession(_enabled: boolean): void {}

  observeVolumeChanges(_enabled: boolean): void {}

  addSystemEventListener<Name extends SystemEventName>(
    _name: Name,
    _callback: SystemEventCallback<Name>
  ): AudioEventSubscription | undefined {
    return undefined;
  }

  requestRecordingPermissions(): Promise<PermissionStatus> {
    return notSupported('requestRecordingPermissions');
  }

  checkRecordingPermissions(): Promise<PermissionStatus> {
    return notSupported('checkRecordingPermissions');
  }

  requestNotificationPermissions(): Promise<PermissionStatus> {
    return notSupported('requestNotificationPermissions');
  }

  checkNotificationPermissions(): Promise<PermissionStatus> {
    return notSupported('checkNotificationPermissions');
  }

  getDevicesInfo(): Promise<AudioDevicesInfo> {
    return notSupported('getDevicesInfo');
  }

  setInputDevice(): Promise<void> {
    return notSupported('setInputDevice');
  }

  setCommunicationDevice(): Promise<void> {
    return notSupported('setCommunicationDevice');
  }

  // No communication device can be selected on web, so none is.
  getCommunicationDevice(): Promise<AudioDeviceInfo | null> {
    return Promise.resolve(null);
  }
}

export default new AudioManager();
