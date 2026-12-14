import { Platform } from 'react-native';

/**
 * Android release builds bundle `require`d audio as `res/raw` resources, which
 * `Image.resolveAssetSource` names without a scheme or a leading slash (for
 * example `assets_voice_sample`). Any other string, a `file://` URI or an
 * absolute path, is a file the native decoder opens itself.
 */
export function isAndroidReleaseAssetName(source: string): boolean {
  return (
    Platform.OS === 'android' &&
    !__DEV__ &&
    !source.startsWith('file://') &&
    !source.startsWith('/')
  );
}
