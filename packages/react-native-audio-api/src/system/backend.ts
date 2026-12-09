import type { IAudioEventEmitter, IAudioManager } from '../jsi-interfaces';

// The HostObjects `install()` injects; the managers are built after it ran.
export const audioManager: IAudioManager = globalThis.__AudioManager;
export const audioEventEmitter: IAudioEventEmitter =
  globalThis.__AudioEventEmitter;
