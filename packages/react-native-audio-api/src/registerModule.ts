import { Image } from 'react-native';

import { AudioApiError } from './errors';
import { registerAudioAPIModule } from './module';
import { NativeAudioAPIModule } from './specs';
import { isAndroidReleaseAssetName } from './utils/androidReleaseAsset';

if (!NativeAudioAPIModule) {
  throw new AudioApiError(
    'Failed to install react-native-audio-api: The native module could not be found.'
  );
}

registerAudioAPIModule({
  native: NativeAudioAPIModule,
  resolveAssetUri: (asset) => Image.resolveAssetSource(asset)?.uri,
  isBundledAsset: isAndroidReleaseAssetName,
});
