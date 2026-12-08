import { AudioApiError } from '../errors';
import type { AudioAPIModule } from './AudioAPIModule';

export type * from './AudioAPIModule';

let registered: AudioAPIModule | undefined;

function isInstalled(): boolean {
  return (
    globalThis.__createAudioContext != null &&
    globalThis.__createOfflineAudioContext != null &&
    globalThis.__createAudioRecorder != null &&
    globalThis.__createAudioBuffer != null &&
    globalThis.__createAudioDecoder != null &&
    globalThis.__createAudioFileUtils != null &&
    globalThis.__AudioEventEmitter != null
  );
}

/**
 * Makes `module` the one the core talks to, and installs the JSI bindings
 * through it unless something already installed them. Each framework's entry
 * calls it before anything else runs.
 */
export function registerAudioAPIModule(module: AudioAPIModule): void {
  registered = module;
  if (!isInstalled()) {
    module.native.install();
  }
}

export function audioAPIModule(): AudioAPIModule {
  if (registered === undefined) {
    throw new AudioApiError(
      'react-native-audio-api is not registered: import it through its entry for your framework.'
    );
  }
  return registered;
}
