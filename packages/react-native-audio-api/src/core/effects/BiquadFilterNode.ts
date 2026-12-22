import { InvalidAccessError } from '../../errors';
import { IBiquadFilterNode } from '../../jsi-interfaces';
import AudioNode from '../AudioNode';
import AudioParam from '../param/AudioParam';
import type BaseAudioContext from '../BaseAudioContext';
import { BiquadFilterOptions } from '../../types';

export default class BiquadFilterNode extends AudioNode {
  get frequency(): AudioParam {
    return this._frequency;
  }
  get detune(): AudioParam {
    return this._detune;
  }
  get Q(): AudioParam {
    return this._Q;
  }
  get gain(): AudioParam {
    return this._gain;
  }

  private readonly _frequency: AudioParam;
  private readonly _detune: AudioParam;
  private readonly _Q: AudioParam;
  private readonly _gain: AudioParam;

  constructor(context: BaseAudioContext, options?: BiquadFilterOptions) {
    const biquadFilter: IBiquadFilterNode = context.context.createBiquadFilter(
      options || {}
    );
    super(context, biquadFilter, options);
    this._frequency = new AudioParam(biquadFilter.frequency, context);
    this._detune = new AudioParam(biquadFilter.detune, context);
    this._Q = new AudioParam(biquadFilter.Q, context);
    this._gain = new AudioParam(biquadFilter.gain, context);
  }

  public get type(): BiquadFilterType {
    return (this.node as IBiquadFilterNode).type;
  }

  public set type(value: BiquadFilterType) {
    (this.node as IBiquadFilterNode).type = value;
  }

  public getFrequencyResponse(
    frequencyArray: Float32Array,
    magResponseOutput: Float32Array,
    phaseResponseOutput: Float32Array
  ) {
    if (
      frequencyArray.length !== magResponseOutput.length ||
      frequencyArray.length !== phaseResponseOutput.length
    ) {
      throw new InvalidAccessError(
        `The lengths of the arrays are not the same frequencyArray: ${frequencyArray.length}, magResponseOutput: ${magResponseOutput.length}, phaseResponseOutput: ${phaseResponseOutput.length}`
      );
    }
    (this.node as IBiquadFilterNode).getFrequencyResponse(
      frequencyArray,
      magResponseOutput,
      phaseResponseOutput
    );
  }
}
