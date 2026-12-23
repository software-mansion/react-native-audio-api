import AudioNode from '../AudioNode';
import AudioParam from '../param/AudioParam';
import type BaseAudioContext from '../BaseAudioContext';
import { DelayOptions } from '../../types';
import { DelayOptionsValidator } from '../../utils/validation';

export default class DelayNode extends AudioNode {
  get delayTime(): AudioParam {
    return this._delayTime;
  }

  private readonly _delayTime: AudioParam;

  constructor(context: BaseAudioContext, options?: DelayOptions) {
    DelayOptionsValidator.validate(options);
    const delay = context.context.createDelay(options || {});
    super(context, delay, options);
    this._delayTime = new AudioParam(delay.delayTime, context);
  }
}
