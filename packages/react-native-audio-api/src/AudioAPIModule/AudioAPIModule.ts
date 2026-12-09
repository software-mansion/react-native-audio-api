import { NativeAudioAPIModule } from '../specs';
import { AudioApiError } from '../errors';

class AudioAPIModule {
  constructor() {
    if (this.#verifyInstallation()) {
      return;
    }

    if (!NativeAudioAPIModule) {
      throw new AudioApiError(
        `Failed to install react-native-audio-api: The native module could not be found.`
      );
    }

    NativeAudioAPIModule.install();
  }

  #verifyInstallation(): boolean {
    return (
      globalThis.__createAudioContext != null &&
      globalThis.__createOfflineAudioContext != null &&
      globalThis.__createAudioRecorder != null &&
      globalThis.__createAudioBuffer != null &&
      globalThis.__createAudioDecoder != null &&
      globalThis.__createAudioFileUtils != null &&
      globalThis.__AudioEventEmitter != null &&
      globalThis.__AudioManager != null
    );
  }
}

export default new AudioAPIModule();
