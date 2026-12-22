import AudioParam from '../param/AudioParam.web';
import AudioBuffer from '../audiodata/AudioBuffer.web';
import type BaseAudioContext from '../BaseAudioContext.web';
import AudioNode from '../AudioNode.web';

import {
  AudioBufferSourceOptions,
  ChannelCountMode,
  ChannelInterpretation,
} from '../../types';
import { AudioBufferSourceNodeStretcher } from '../custom';
import { AudioBufferSourceNodeStandard } from '../utils';

// Not an AudioNode subclass: the pitch-correction backend creates its browser node only
// after its worklet loads, so the AudioNode members are provided here instead.
export default class AudioBufferSourceNode {
  readonly context: BaseAudioContext;
  readonly numberOfInputs = 0;
  readonly numberOfOutputs = 1;

  // A source has no inputs, so the spec makes these settable but without effect.
  channelCount: number;
  channelCountMode: ChannelCountMode;
  channelInterpretation: ChannelInterpretation;

  private node: AudioBufferSourceNodeStretcher | AudioBufferSourceNodeStandard;

  constructor(context: BaseAudioContext, options?: AudioBufferSourceOptions) {
    this.context = context;
    this.channelCount = options?.channelCount ?? 2;
    this.channelCountMode = options?.channelCountMode ?? 'max';
    this.channelInterpretation = options?.channelInterpretation ?? 'speakers';
    this.node = options?.pitchCorrection
      ? new AudioBufferSourceNodeStretcher(context, options)
      : new AudioBufferSourceNodeStandard(context, options);
  }

  connect(destination: AudioNode | AudioParam): AudioNode | AudioParam {
    if (this.context !== destination.context) {
      throw new Error(
        'Source and destination are from different BaseAudioContexts'
      );
    }

    return this.node.connect(destination);
  }

  disconnect(destination?: AudioNode | AudioParam): void {
    this.node.disconnect(destination);
  }

  start(when: number = 0, offset?: number, duration?: number): void {
    this.node.start(when, offset, duration);
  }

  stop(when?: number): void {
    this.node.stop(when);
  }

  get onended(): ((event: Event) => void) | null {
    return this.node.onended;
  }

  set onended(callback: ((event: Event) => void) | null) {
    this.node.onended = callback;
  }

  get detune(): AudioParam {
    return this.node.detune;
  }

  get playbackRate(): AudioParam {
    return this.node.playbackRate;
  }

  get buffer(): AudioBuffer | null {
    return this.node.buffer;
  }

  set buffer(buffer: AudioBuffer | null) {
    this.node.buffer = buffer;
  }

  get loop(): boolean {
    return this.node.loop;
  }

  set loop(value: boolean) {
    this.node.loop = value;
  }

  get loopStart(): number {
    return this.node.loopStart;
  }

  set loopStart(value: number) {
    this.node.loopStart = value;
  }

  get loopEnd(): number {
    return this.node.loopEnd;
  }

  set loopEnd(value: number) {
    this.node.loopEnd = value;
  }

  /** Todo: compensate stretcher latency here if applied */
  getLatency(): number {
    return 0;
  }

  get loopSkip(): boolean {
    return this.node.loopSkip;
  }

  set loopSkip(value: boolean) {
    this.node.loopSkip = value;
  }

  get onloopended(): ((event: object) => void) | undefined {
    return this.node.onloopended;
  }

  set onloopended(callback: ((event: object) => void) | null) {
    this.node.onloopended = callback;
  }
}
