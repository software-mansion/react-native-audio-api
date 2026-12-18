import type {
  AudioDeviceInfo,
  AudioDevicesInfo,
  AudioFocusType,
  PermissionStatus,
} from '../system/types';

type NotificationType = 'playback' | 'recording';
type NotificationOptions = {
  [key: string]: string | boolean | number | undefined;
};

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
  observeRecordingInterruptions(enabled: boolean): void;
  isRecordingInterrupted(): boolean;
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
  ): Promise<void>;
  hideNotification(key: string): Promise<void>;
  readAndroidReleaseAssetBytesAsBase64(assetPath: string): Promise<string>;
}

/** Everything the core needs from the framework that hosts it. */
export interface AudioAPIModule {
  native: AudioAPINativeModule;
  /** The URI of a bundled asset (the number an asset `require` returns). */
  resolveAssetUri(asset: number): string | undefined;
  /**
   * Whether `path` is the resource name of an asset in an Android release
   * build, which only `native.readAndroidReleaseAssetBytesAsBase64` can read.
   * `false` everywhere else, even for a bundled asset.
   */
  isAndroidReleaseAssetName(path: string): boolean;
}
