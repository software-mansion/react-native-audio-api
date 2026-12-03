import { Android, iOS } from 'nitro-core';
import type { HybridObject } from 'nitro-core';

export * from '#nitro/AudioSystem';

export type PermissionStatus = 'Undetermined' | 'Denied' | 'Granted';
export type AudioFocusType =
  | 'gain'
  | 'gainTransient'
  | 'gainTransientExclusive'
  | 'gainTransientMayDuck';
export type NotificationType = 'playback' | 'recording' | 'simple';

export interface IOSSessionOptions {
  category?: string;
  mode?: string;
  options?: string[];
  allowHaptics?: boolean;
  notifyOthersOnDeactivation?: boolean;
}

export interface AndroidSessionOptions {
  mode?: string;
  communicationDevice?: string;
}

export interface AudioDeviceInfo {
  id: string;
  name: string;
  category: string;
}

export interface AudioDevicesInfo {
  availableInputs: AudioDeviceInfo[];
  availableOutputs: AudioDeviceInfo[];
  currentInputs: AudioDeviceInfo[];
  currentOutputs: AudioDeviceInfo[];
}

export interface NotificationOpResponse {
  success: boolean;
  error?: string;
}

/**
 * The system side of the audio API (session, permissions, devices,
 * notifications), over the same platform managers React Native's
 * `AudioAPIModule` uses. Mirrors `AudioAPINativeModule` in
 * react-native-audio-api's `src/AudioAPIModule/AudioAPIModule.ts`, minus
 * `install`.
 */
@iOS({
  language: 'c++',
  implementation: {
    className: 'HybridAudioSystem',
    include: '<NitroAudioAPI/HybridAudioSystem.hpp>',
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

  observeAudioInterruptions(focusType: AudioFocusType, enabled: boolean): void;
  activelyReclaimSession(enabled: boolean): void;
  observeVolumeChanges(enabled: boolean): void;
  getSystemVolume(): number;

  requestRecordingPermissions(): Promise<PermissionStatus>;
  checkRecordingPermissions(): Promise<PermissionStatus>;
  requestNotificationPermissions(): Promise<PermissionStatus>;
  checkNotificationPermissions(): Promise<PermissionStatus>;

  getDevicesInfo(): Promise<AudioDevicesInfo>;
  setInputDevice(deviceId?: string): Promise<void>;
  setCommunicationDevice(device: string): Promise<void>;
  getCommunicationDevice(): Promise<AudioDeviceInfo | undefined>;

  showNotification(
    type: NotificationType,
    key: string,
    options: Record<string, string | number | boolean>
  ): Promise<NotificationOpResponse>;
  hideNotification(key: string): Promise<NotificationOpResponse>;
  isNotificationActive(key: string): Promise<boolean>;
}
