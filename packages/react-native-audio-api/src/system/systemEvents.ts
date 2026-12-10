import { AudioEventEmitter } from '../events';

/** The emitter every system manager listens on: the one `install()` injected. */
export default new AudioEventEmitter(globalThis.__AudioEventEmitter);
