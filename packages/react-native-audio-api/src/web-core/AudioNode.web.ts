import type BaseAudioContext from './BaseAudioContext.web';
import { ChannelCountMode, ChannelInterpretation } from '../types';
import AudioParam from './param/AudioParam.web';

export default class AudioNode {
  readonly context: BaseAudioContext;
  readonly numberOfInputs: number;
  readonly numberOfOutputs: number;

  /** @internal */
  readonly node: globalThis.AudioNode;

  constructor(context: BaseAudioContext, node: globalThis.AudioNode) {
    this.context = context;
    this.node = node;
    this.numberOfInputs = this.node.numberOfInputs;
    this.numberOfOutputs = this.node.numberOfOutputs;
  }

  public get channelCount(): number {
    return this.node.channelCount;
  }

  public set channelCount(value: number) {
    this.node.channelCount = value;
  }

  public get channelCountMode(): ChannelCountMode {
    return this.node.channelCountMode;
  }

  public set channelCountMode(value: ChannelCountMode) {
    this.node.channelCountMode = value;
  }

  public get channelInterpretation(): ChannelInterpretation {
    return this.node.channelInterpretation;
  }

  public set channelInterpretation(value: ChannelInterpretation) {
    this.node.channelInterpretation = value;
  }

  public connect(
    destination: AudioNode,
    output?: number,
    input?: number
  ): AudioNode;

  public connect(destination: AudioParam, output?: number): void;
  public connect(
    destination: AudioNode | AudioParam,
    output?: number,
    input?: number
  ): AudioNode | void {
    if (destination instanceof AudioParam) {
      this.node.connect(destination.param, output);
      return;
    }

    this.node.connect(destination.node, output, input);
    return destination;
  }

  public disconnect(): void;
  public disconnect(output: number): void;
  public disconnect(
    destination: AudioNode,
    output?: number,
    input?: number
  ): void;

  public disconnect(destination: AudioParam, output?: number): void;
  public disconnect(
    ...args: (AudioNode | AudioParam | number | undefined)[]
  ): void {
    this.node.disconnect(
      ...(args.map(unwrap) as Parameters<globalThis.AudioNode['disconnect']>)
    );
  }
}

/** The browser only knows its own objects. */
function unwrap<T>(arg: T | AudioNode | AudioParam) {
  if (arg instanceof AudioNode) {
    return arg.node;
  }
  return arg instanceof AudioParam ? arg.param : arg;
}
