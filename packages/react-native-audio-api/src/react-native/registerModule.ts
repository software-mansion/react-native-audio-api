import { Image, Platform } from 'react-native';

import { AudioApiError } from '../errors';
import { registerAudioAPIModule } from '../module';
import { NativeAudioAPIModule } from './specs';

if (!NativeAudioAPIModule) {
  throw new AudioApiError(
    'Failed to install react-native-audio-api: The native module could not be found.'
  );
}

/**
 * Android release builds bundle `require`d audio as `res/raw` resources, which
 * `Image.resolveAssetSource` names without a scheme or a leading slash (for
 * example `assets_voice_sample`). Any other string, a `file://` URI or an
 * absolute path, is a file the native decoder opens itself.
 */
function isAndroidReleaseAssetName(source: string): boolean {
  return (
    Platform.OS === 'android' &&
    !__DEV__ &&
    !source.startsWith('file://') &&
    !source.startsWith('/')
  );
}

registerAudioAPIModule({
  native: NativeAudioAPIModule,
  resolveAssetUri: (asset) => Image.resolveAssetSource(asset)?.uri,
  isAndroidReleaseAssetName,
});
