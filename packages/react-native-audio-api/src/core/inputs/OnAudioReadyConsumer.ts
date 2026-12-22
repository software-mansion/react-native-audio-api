import { AudioEventEmitter, AudioEventSubscription } from '../../events';
import { OnAudioReadyEventType } from '../../events/types';
import { AudioRecorderCallbackOptions } from '../../types';
import AudioBuffer from '../../audiodata/AudioBuffer';
import AudioConsumer from './AudioConsumer';

/**
 * The consumer behind {@link AudioRecorder.onAudioReady}: delivers each buffer
 * to `callback` through an `audioReady` event subscription it owns, which
 * {@link release} removes.
 *
 * @internal
 */
export default class OnAudioReadyConsumer extends AudioConsumer {
  private readonly subscription: AudioEventSubscription;

  constructor(
    audioEventEmitter: AudioEventEmitter,
    options: AudioRecorderCallbackOptions,
    callback: (event: OnAudioReadyEventType) => void
  ) {
    const subscription = audioEventEmitter.addAudioEventListener(
      'audioReady',
      (event) => {
        callback({ ...event, buffer: new AudioBuffer(event.buffer) });
      }
    );
    super(
      globalThis.__createAudioReadyConsumer({
        sampleRate: options.sampleRate,
        bufferLength: options.bufferLength,
        channelCount: options.channelCount,
        callbackId: subscription.subscriptionId,
      })
    );
    this.subscription = subscription;
  }

  /** Stops delivering events to the callback. */
  release(): void {
    this.subscription.remove();
  }
}
