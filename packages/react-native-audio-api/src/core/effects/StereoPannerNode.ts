import { IStereoPannerNode } from '../../jsi-interfaces';
import { StereoPannerOptions } from '../../types';
import AudioNode from '../AudioNode';
import AudioParam from '../param/AudioParam';
import type BaseAudioContext from '../BaseAudioContext';

export default class StereoPannerNode extends AudioNode {
  get pan(): AudioParam {
    return this._pan;
  }

  private readonly _pan: AudioParam;

  constructor(context: BaseAudioContext, options?: StereoPannerOptions) {
    const pan: IStereoPannerNode = context.context.createStereoPanner(
      options || {}
    );
    super(context, pan, options);
    this._pan = new AudioParam(pan.pan, context);
  }
}
