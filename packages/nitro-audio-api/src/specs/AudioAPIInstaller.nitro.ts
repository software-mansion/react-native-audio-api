import { Android, iOS } from 'nitro-core';
import type { HybridObject } from 'nitro-core';

export * from '#nitro/AudioAPIInstaller';

/**
 * Installs the audio API's JSI globals (`__createAudioContext`, ...) into the calling runtime.
 * `install` is registered as a raw JSI method, so it receives the runtime it runs on.
 */
@iOS({
  language: 'c++',
  implementation: {
    className: 'HybridAudioAPIInstaller',
    include: '<NitroAudioAPI/HybridAudioAPIInstaller.hpp>',
  },
})
@Android({
  language: 'c++',
  implementation: {
    className: 'HybridAudioAPIInstaller',
    include: '<NitroAudioAPI/HybridAudioAPIInstaller.hpp>',
  },
})
export declare class AudioAPIInstaller extends HybridObject {
  public constructor();
  install(): boolean;
}
