import { InvalidStateError, NotSupportedError } from '../errors';
import { assertSupportedSampleRate } from '../utils/validation';
import { IOfflineAudioContext } from '../jsi-interfaces';
import { OfflineAudioContextOptions } from '../types';
import AudioBuffer from '../audiodata/AudioBuffer';
import BaseAudioContext from './BaseAudioContext';

export interface OfflineAudioCompletionEvent {
  type: 'complete';
  target: OfflineAudioContext;
  renderedBuffer: AudioBuffer;
}

export default class OfflineAudioContext extends BaseAudioContext<IOfflineAudioContext> {
  private isRendering: boolean;

  public oncomplete: ((event: OfflineAudioCompletionEvent) => void) | null;

  constructor(options: OfflineAudioContextOptions);
  constructor(numberOfChannels: number, length: number, sampleRate: number);
  constructor(
    arg0: OfflineAudioContextOptions | number,
    arg1?: number,
    arg2?: number
  ) {
    if (typeof arg0 === 'object') {
      const { numberOfChannels, length, sampleRate } = arg0;
      assertSupportedSampleRate(sampleRate);
      super(
        globalThis.__createOfflineAudioContext(
          numberOfChannels,
          length,
          sampleRate
        )
      );
    } else if (
      typeof arg0 === 'number' &&
      typeof arg1 === 'number' &&
      typeof arg2 === 'number'
    ) {
      assertSupportedSampleRate(arg2);
      super(globalThis.__createOfflineAudioContext(arg0, arg1, arg2));
    } else {
      throw new NotSupportedError('Invalid constructor arguments');
    }

    this.isRendering = false;
    this.oncomplete = null;
  }

  async resume(): Promise<undefined> {
    return this.transitionTo('running', this.context.resume());
  }

  async suspend(suspendTime: number): Promise<undefined> {
    return this.transitionTo('suspended', this.context.suspend(suspendTime));
  }

  async startRendering(): Promise<AudioBuffer> {
    if (this.isRendering) {
      throw new InvalidStateError('OfflineAudioContext is already rendering');
    }

    this.isRendering = true;
    this.publishedState = 'running';
    const audioBuffer = await this.context.startRendering();
    this.publishedState = 'closed';

    const renderedBuffer = new AudioBuffer(audioBuffer);
    // A separate task, as the spec orders it: the caller's `await` resumes
    // before `complete` fires, and a throwing handler is reported instead of
    // rejecting a finished render.
    setTimeout(() => {
      this.oncomplete?.({
        type: 'complete',
        target: this,
        renderedBuffer,
      });
    });

    return renderedBuffer;
  }
}
