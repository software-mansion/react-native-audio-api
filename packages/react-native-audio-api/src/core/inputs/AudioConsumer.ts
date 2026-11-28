import type { IAudioConsumer } from '../../jsi-interfaces';

export default class AudioConsumer {
  /** @internal */
  readonly consumer: IAudioConsumer;

  constructor(consumer: IAudioConsumer) {
    this.consumer = consumer;
  }
}
