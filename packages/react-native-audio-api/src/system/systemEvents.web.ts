import { AudioEventEmitter } from '../events';

/**
 * The browser sends no system events, so listeners are accepted and never
 * called.
 */
export default new AudioEventEmitter({
  addAudioEventListener: () => '',
  removeAudioEventListener: () => {},
});
