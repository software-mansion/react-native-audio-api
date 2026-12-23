import { IOscillatorNode } from '../../jsi-interfaces';
import AudioScheduledSourceNode from './AudioScheduledSourceNode';
import AudioParam from '../param/AudioParam';
import type BaseAudioContext from '../BaseAudioContext';
import PeriodicWave from '../effects/PeriodicWave';
import { InvalidStateError } from '../../errors';
import { OscillatorOptions } from '../../types';
import { OscillatorOptionsValidator } from '../../utils/validation';

export default class OscillatorNode extends AudioScheduledSourceNode {
  get frequency(): AudioParam {
    return this._frequency;
  }
  get detune(): AudioParam {
    return this._detune;
  }

  private readonly _frequency: AudioParam;
  private readonly _detune: AudioParam;

  constructor(context: BaseAudioContext, options?: OscillatorOptions) {
    if (options?.periodicWave) {
      options.type = 'custom';
    }

    OscillatorOptionsValidator.validate(options);

    // Native createOscillator expects the JSI PeriodicWave HostObject, not the
    // TS wrapper (same unwrap as setPeriodicWave).
    const nativeOptions = options?.periodicWave
      ? { ...options, periodicWave: options.periodicWave.periodicWave }
      : options || {};
    const node = context.context.createOscillator(nativeOptions);
    super(context, node, options);
    this._frequency = new AudioParam(node.frequency, context);
    this._detune = new AudioParam(node.detune, context);
  }

  public get type(): OscillatorType {
    return (this.node as IOscillatorNode).type;
  }

  public set type(value: OscillatorType) {
    if (value === 'custom') {
      throw new InvalidStateError(
        "'type' cannot be set directly to 'custom'.  Use setPeriodicWave() to create a custom Oscillator type."
      );
    }

    (this.node as IOscillatorNode).type = value;
  }

  public setPeriodicWave(wave: PeriodicWave): void {
    (this.node as IOscillatorNode).setPeriodicWave(wave.periodicWave);
  }
}
