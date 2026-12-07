import { Image, Platform } from 'react-native';

import { AudioApiError } from '../errors';
import { NativeAudioAPIModule } from './specs';
import { registerAudioAPIModule } from '../module';

if (!NativeAudioAPIModule) {
  throw new AudioApiError(
    'Failed to install react-native-audio-api: The native module could not be found.'
  );
}

registerAudioAPIModule({
  native: NativeAudioAPIModule,
  resolveAssetUri: (asset) => Image.resolveAssetSource(asset)?.uri,
  // Release builds bundle Android assets as raw resources, named after the resource
  // (asset_example_file): a file:// URI or an absolute path is a file, which the
  // reader of bundled assets cannot open.
  isBundledAsset: (path) =>
    Platform.OS === 'android' &&
    !__DEV__ &&
    !path.startsWith('file://') &&
    !path.startsWith('/'),
});
