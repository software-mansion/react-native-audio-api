import type {
  AudioDeviceInfo,
  AudioDevicesInfo,
  AudioFocusType,
  PermissionStatus,
} from '../system/types';

export type NotificationType = 'playback' | 'recording' | 'simple';
export type NotificationOptions = {
  [key: string]: string | boolean | number | undefined;
};
export type NotificationOpResponse = { success: boolean; error?: string };

/**
 * The host's native module: React Native's TurboModule
 * (`specs/NativeAudioAPIModule.ts`, which must stay assignable to this), or
 * another framework's module with the same methods.
 */
export interface AudioAPINativeModule {
  install(): boolean;
  getDevicePreferredSampleRate(): number;
  isFfmpegEnabled(): boolean;

  setAudioSessionActivity(enabled: boolean): Promise<void>;
  setSystemOptions(ios: object, android: object): void;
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
  setInputDevice(deviceId: string | null): Promise<void>;
  setCommunicationDevice(device: string): Promise<void>;
  getCommunicationDevice(): Promise<AudioDeviceInfo | null>;

  showNotification(
    type: NotificationType,
    key: string,
    options: NotificationOptions
  ): Promise<NotificationOpResponse>;
  hideNotification(key: string): Promise<NotificationOpResponse>;
  isNotificationActive(key: string): Promise<boolean>;
  readAndroidReleaseAssetBytesAsBase64(assetPath: string): Promise<string>;
}

/** Everything the core needs from the framework that hosts it. */
export interface AudioAPIModule {
  native: AudioAPINativeModule;
  /** The URI of a bundled asset (the number an asset `require` returns). */
  resolveAssetUri(asset: number): string | undefined;
  /**
   * Whether `path` names an asset bundled into the app binary, which only
   * `native.readAndroidReleaseAssetBytesAsBase64` can read.
   */
  isBundledAsset(path: string): boolean;
}
