import { Android, iOS } from 'nitro-core';
import type { HybridObject } from 'nitro-core';
import type {
  AudioDeviceInfo,
  AudioDevicesInfo,
} from '../../shared/src/system/types';

export * from '#nitro/AudioSystem';

// Plain strings where the core has unions: the shared native layers parse JS's names themselves.

interface IOSSessionOptions {
  category?: string;
  mode?: string;
  options?: string[];
  allowHaptics?: boolean;
  notifyOthersOnDeactivation?: boolean;
}

interface AndroidSessionOptions {
  mode?: string;
  communicationDevice?: string;
}

/**
 * The calls of the core's `AudioAPINativeModule` that reach each platform's
 * shared `AudioSystem`. A rejection's message is `<code>message</code>`, as
 * Nitro carries no error codes.
 */
@iOS({
  language: 'c++',
  implementation: {
    className: 'HybridAudioSystem',
    include: '<HybridAudioSystem.hpp>',
  },
})
@Android({
  language: 'kotlin',
  implementation: { className: 'HybridAudioSystem' },
})
export declare class AudioSystem extends HybridObject {
  public constructor();

  getDevicePreferredSampleRate(): number;
  isFfmpegEnabled(): boolean;

  setAudioSessionActivity(enabled: boolean): Promise<void>;
  setSystemOptions(
    ios: IOSSessionOptions,
    android: AndroidSessionOptions
  ): void;
  disableSessionManagement(): void;

  observeAudioInterruptions(focusType: string, enabled: boolean): void;
  observeRecordingInterruptions(enabled: boolean): void;
  isRecordingInterrupted(): boolean;
  activelyReclaimSession(enabled: boolean): void;
  observeVolumeChanges(enabled: boolean): void;
  getSystemVolume(): number;

  requestRecordingPermissions(): Promise<string>;
  checkRecordingPermissions(): Promise<string>;
  requestNotificationPermissions(): Promise<string>;
  checkNotificationPermissions(): Promise<string>;

  getDevicesInfo(): Promise<AudioDevicesInfo>;
  setInputDevice(deviceId?: string): Promise<void>;
  setCommunicationDevice(device: string): Promise<void>;
  getCommunicationDevice(): Promise<AudioDeviceInfo | undefined>;

  showNotification(
    type: string,
    key: string,
    options: Record<string, boolean | string | number>
  ): Promise<void>;
  hideNotification(key: string): Promise<void>;
}
