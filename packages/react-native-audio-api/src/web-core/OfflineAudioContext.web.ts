import { OfflineAudioContextOptions } from '../types';
import { NotSupportedError } from '../errors';
import { assertSupportedSampleRate } from '../utils/validation';
import BaseAudioContext from './BaseAudioContext.web';
import AudioBuffer from './AudioBuffer.web';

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

  /** The rendered buffer's length in sample-frames. */
  public get length(): number {
    return this.context.length;
  }

  async startRendering(): Promise<AudioBuffer> {
    const renderedBuffer = new AudioBuffer(await this.context.startRendering());
    // Queued before the return so it runs ahead of the caller's `await`, as the
    // spec orders it, and a throwing handler is reported instead of rejecting
    // a finished render.
    queueMicrotask(() => {
      this.oncomplete?.({ type: 'complete', target: this, renderedBuffer });
    });
    return renderedBuffer;
  }

  async resume(): Promise<void> {
    await this.context.resume();
  }

  async suspend(suspendTime: number): Promise<void> {
    await this.context.suspend(suspendTime);
  }
}
