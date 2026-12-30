import type { EventEmptyType, EventTypeWithValue } from '../../events/types';
import type { AudioBufferSourceOptions } from '../../types';
import {
  assertCanSetBuffer,
  assertCanStart,
  assertCanStop,
} from '../../utils/validation';
import type BaseAudioContext from '../BaseAudioContext.web';
import AudioBuffer from '../audiodata/AudioBuffer.web';
import EngineSource from '../engine/EngineSource';
import AudioParam from '../param/AudioParam.web';
import AudioScheduledSourceNode from './AudioScheduledSourceNode.web';

/**
 * Plays with the native engine. Unlike the browser's own source, it can keep
 * the pitch, and it sounds the same as on iOS and Android.
 */
export default class AudioBufferSourceNode extends AudioScheduledSourceNode {
  readonly playbackRate: AudioParam;
  readonly detune: AudioParam;

  private readonly source: EngineSource;
  private currentBuffer: AudioBuffer | null = null;
  private bufferHasBeenSet = false;
  private positionIntervalMs = 100;

  constructor(
    context: BaseAudioContext,
    options: AudioBufferSourceOptions = {}
  ) {
    const source = new EngineSource(context.context, options);
    super(context, source.node);
    this.source = source;
    this.channelCount = options.channelCount ?? 2;
    this.channelCountMode = options.channelCountMode ?? 'max';
    this.channelInterpretation = options.channelInterpretation ?? 'speakers';
    this.playbackRate = new AudioParam(source.playbackRate, context);
    this.detune = new AudioParam(source.detune, context);
    if (options.buffer) {
      this.buffer = options.buffer as AudioBuffer;
    }
  }

  start(when: number = 0, offset: number = 0, duration?: number): void {
    assertCanStart(this.hasBeenStarted, when, offset, duration);
    this.hasBeenStarted = true;
    this.source.start(when, offset, duration);
  }

  stop(when: number = 0): void {
    assertCanStop(this.hasBeenStarted, when);
    this.source.stop(when);
  }

  get buffer(): AudioBuffer | null {
    return this.currentBuffer;
  }

  set buffer(buffer: AudioBuffer | null) {
    assertCanSetBuffer(buffer, AudioBuffer, this.bufferHasBeenSet);
    this.currentBuffer = buffer;
    this.bufferHasBeenSet ||= buffer !== null;
    this.source.setBuffer(buffer && buffer.buffer);
  }

  get loop(): boolean {
    return this.source.state.loop;
  }

  set loop(loop: boolean) {
    this.source.update({ loop });
  }

  get loopStart(): number {
    return this.source.state.loopStart;
  }

  set loopStart(loopStart: number) {
    this.source.update({ loopStart });
  }

  get loopEnd(): number {
    return this.source.state.loopEnd;
  }

  set loopEnd(loopEnd: number) {
    this.source.update({ loopEnd });
  }

  get onloopended(): ((event: EventEmptyType) => void) | null {
    return this.source.onloopended;
  }

  set onloopended(callback: ((event: EventEmptyType) => void) | null) {
    this.source.onloopended = callback;
  }

  get onpositionchanged(): ((event: EventTypeWithValue) => void) | null {
    return this.source.onpositionchanged;
  }

  set onpositionchanged(
    callback: ((event: EventTypeWithValue) => void) | null
  ) {
    this.source.onpositionchanged = callback;
    this.updatePositionInterval();
  }

  /** In milliseconds. */
  get onpositionchangedInterval(): number {
    return this.positionIntervalMs;
  }

  set onpositionchangedInterval(interval: number) {
    this.positionIntervalMs = interval;
    this.updatePositionInterval();
  }

  private updatePositionInterval(): void {
    const frames = (this.positionIntervalMs / 1000) * this.context.sampleRate;
    this.source.update({
      positionInterval: this.onpositionchanged ? Math.max(1, frames) : 0,
    });
  }
}
