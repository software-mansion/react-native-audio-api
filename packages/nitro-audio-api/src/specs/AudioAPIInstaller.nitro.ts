import { Android, iOS } from 'nitro-core';
import type { HybridObject } from 'nitro-core';

export * from '#nitro/AudioAPIInstaller';

/** Installs the audio API's JSI globals into the runtime that calls it. */
@iOS({
  language: 'c++',
  implementation: {
    className: 'HybridAudioAPIInstaller',
    include: '<HybridAudioAPIInstaller.hpp>',
  },
})
@Android({
  language: 'c++',
  implementation: {
    className: 'HybridAudioAPIInstaller',
    include: '<HybridAudioAPIInstaller.hpp>',
  },
})
export declare class AudioAPIInstaller extends HybridObject {
  public constructor();
  install(): boolean;
}
