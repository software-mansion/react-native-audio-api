'use strict';
import type { TurboModule } from 'react-native';
import { TurboModuleRegistry } from 'react-native';
import { PermissionStatus } from '../system/types';

interface Spec extends TurboModule {
  install(): boolean;
  isFfmpegEnabled(): boolean;

  // Permissions live here, not on `__AudioManager`: a request waits on a dialog, which the
  // framework's own promise carries.
  requestRecordingPermissions(): Promise<PermissionStatus>;
  checkRecordingPermissions(): Promise<PermissionStatus>;
  requestNotificationPermissions(): Promise<PermissionStatus>;
  checkNotificationPermissions(): Promise<PermissionStatus>;

  // Android-only: reads bundled asset bytes and returns a Base64 string.
  readAndroidReleaseAssetBytesAsBase64(assetPath: string): Promise<string>;
}

const NativeAudioAPIModule = TurboModuleRegistry.get<Spec>('AudioAPIModule')!;

export { NativeAudioAPIModule };
