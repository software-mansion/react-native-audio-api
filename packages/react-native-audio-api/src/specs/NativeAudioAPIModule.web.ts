import type { TurboModule } from 'react-native';
import type { PermissionStatus } from '../system/types';

// copy of spec from NativeAudioAPIModule.ts
interface Spec extends TurboModule {
  install(): boolean;
  isFfmpegEnabled(): boolean;
  readAndroidReleaseAssetBytesAsBase64(assetPath: string): Promise<string>;
  requestRecordingPermissions(): Promise<PermissionStatus>;
  checkRecordingPermissions(): Promise<PermissionStatus>;
  requestNotificationPermissions(): Promise<PermissionStatus>;
  checkNotificationPermissions(): Promise<PermissionStatus>;
}

const mockSync =
  <T>(value: T) =>
  () =>
    value;

// The browser asks for the microphone itself, when `getUserMedia` first runs.
const granted = () => Promise.resolve<PermissionStatus>('Granted');

const NativeAudioAPIModule: Spec = {
  install: mockSync(true),
  isFfmpegEnabled: mockSync(true),
  readAndroidReleaseAssetBytesAsBase64: () =>
    Promise.reject(
      new Error('readAndroidReleaseAssetBytesAsBase64 is not supported on web')
    ),
  requestRecordingPermissions: granted,
  checkRecordingPermissions: granted,
  requestNotificationPermissions: granted,
  checkNotificationPermissions: granted,
};

export { NativeAudioAPIModule };
