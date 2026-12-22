import { IGainNode } from '../../jsi-interfaces';
import { GainOptions } from '../../types';
import AudioNode from '../AudioNode';
import AudioParam from '../param/AudioParam';
import type BaseAudioContext from '../BaseAudioContext';

export default class GainNode extends AudioNode {
  get gain(): AudioParam {
    return this._gain;
  }

  private readonly _gain: AudioParam;

  constructor(context: BaseAudioContext, options?: GainOptions) {
    const gainNode: IGainNode = context.context.createGain(options || {});
    super(context, gainNode, options);
    this._gain = new AudioParam(gainNode.gain, context);
  }
}
