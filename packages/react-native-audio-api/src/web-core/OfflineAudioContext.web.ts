import { OfflineAudioContextOptions } from '../types';
import { NotSupportedError } from '../errors';
import { assertSupportedSampleRate } from '../utils/validation';
import BaseAudioContext from './BaseAudioContext.web';
import AudioBuffer from './audiodata/AudioBuffer.web';
import { releaseSources, whenSourcesHaveArrived } from './engine';

function createBrowserOfflineContext(
  arg0: OfflineAudioContextOptions | number,
  arg1?: number,
  arg2?: number
): globalThis.OfflineAudioContext {
  if (typeof arg0 === 'object') {
    assertSupportedSampleRate(arg0.sampleRate);
    return new window.OfflineAudioContext(arg0);
  }

  if (typeof arg1 === 'number' && typeof arg2 === 'number') {
    assertSupportedSampleRate(arg2);
    return new window.OfflineAudioContext(arg0, arg1, arg2);
  }

  throw new NotSupportedError('Invalid constructor arguments');
}

export interface OfflineAudioCompletionEvent {
  type: 'complete';
  target: OfflineAudioContext;
  renderedBuffer: AudioBuffer;
}

export default class OfflineAudioContext extends BaseAudioContext<globalThis.OfflineAudioContext> {
  public oncomplete: ((event: OfflineAudioCompletionEvent) => void) | null =
    null;

  constructor(options: OfflineAudioContextOptions);
  constructor(numberOfChannels: number, length: number, sampleRate: number);
  constructor(
    arg0: OfflineAudioContextOptions | number,
    arg1?: number,
    arg2?: number
  ) {
    super(createBrowserOfflineContext(arg0, arg1, arg2));
  }

  async startRendering(): Promise<AudioBuffer> {
    await whenSourcesHaveArrived(this.context);
    const renderedBuffer = new AudioBuffer(await this.context.startRendering());
    releaseSources(this.context, false);
    // A separate task, as the spec orders it: the caller's `await` resumes
    // before `complete` fires, and a throwing handler is reported instead of
    // rejecting a finished render.
    setTimeout(() => {
      this.oncomplete?.({ type: 'complete', target: this, renderedBuffer });
    });
    return renderedBuffer;
  }

  async resume(): Promise<void> {
    await whenSourcesHaveArrived(this.context);
    await this.context.resume();
  }

  async suspend(suspendTime: number): Promise<void> {
    await this.context.suspend(suspendTime);
  }
}
