import AudioParam from '../param/AudioParam';
import type BaseAudioContext from '../BaseAudioContext';
import { EventTypeWithValue } from '../../events/types';
import { IAudioBufferBaseSourceNode } from '../../jsi-interfaces';
import AudioScheduledSourceNode from './AudioScheduledSourceNode';
import { AudioNodeOptions } from '../../types';
import { AudioEventSubscription } from '../../events';

export default class AudioBufferBaseSourceNode extends AudioScheduledSourceNode {
  get playbackRate(): AudioParam {
    return this._playbackRate;
  }
  get detune(): AudioParam {
    return this._detune;
  }
  private onpositionchangedCallback?: (event: EventTypeWithValue) => void;
  private onPositionChangedSubscription: AudioEventSubscription | null = null;

  private readonly _playbackRate: AudioParam;
  private readonly _detune: AudioParam;

  constructor(
    context: BaseAudioContext,
    node: IAudioBufferBaseSourceNode,
    options?: AudioNodeOptions
  ) {
    super(context, node, options);

    this._detune = new AudioParam(node.detune, context);
    this._playbackRate = new AudioParam(node.playbackRate, context);
  }

  public get onpositionchanged():
    | ((event: EventTypeWithValue) => void)
    | undefined {
    return this.onpositionchangedCallback;
  }

  public set onpositionchanged(
    callback: ((event: EventTypeWithValue) => void) | null
  ) {
    this.onPositionChangedSubscription?.remove();
    this.onPositionChangedSubscription = null;

    if (!callback) {
      (this.node as IAudioBufferBaseSourceNode).onpositionchanged = '0';
      this.onpositionchangedCallback = undefined;
      return;
    }

    this.onpositionchangedCallback = callback;
    this.onPositionChangedSubscription =
      this.audioEventEmitter.addAudioEventListener('positionChanged', callback);

    (this.node as IAudioBufferBaseSourceNode).onpositionchanged =
      this.onPositionChangedSubscription.subscriptionId;
  }

  public get onpositionchangedInterval(): number {
    return (this.node as IAudioBufferBaseSourceNode).onpositionchangedInterval;
  }

  public set onpositionchangedInterval(value: number) {
    (this.node as IAudioBufferBaseSourceNode).onpositionchangedInterval = value;
  }

  public getLatency(): number {
    return (
      (this.node as IAudioBufferBaseSourceNode).getOutputLatency() +
      (this.node as IAudioBufferBaseSourceNode).getInputLatency() *
        (this.node as IAudioBufferBaseSourceNode).playbackRate.value
    );
  }
}
