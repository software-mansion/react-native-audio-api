import { Image, Platform } from 'react-native';

import { AudioApiError } from '../errors';
import { NativeAudioAPIModule } from '../specs';
import { registerAudioAPIModule } from './index';

if (!NativeAudioAPIModule) {
  throw new AudioApiError(
    'Failed to install react-native-audio-api: The native module could not be found.'
  );
}

registerAudioAPIModule({
  native: NativeAudioAPIModule,
  resolveAssetUri: (asset) => Image.resolveAssetSource(asset)?.uri,
  // Release builds bundle Android assets as raw resources, named without a scheme or extension.
  isBundledAsset: (path) =>
    Platform.OS === 'android' && !__DEV__ && !path.startsWith('file://'),
});
