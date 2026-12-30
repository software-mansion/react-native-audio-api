import type BaseAudioContext from '../BaseAudioContext.web';

/** Does not check any arguments: the browser does, as the spec says. */
export default class AudioParam {
  readonly defaultValue: number;
  readonly minValue: number;
  readonly maxValue: number;
  /** @internal */
  readonly param: globalThis.AudioParam;
  /** @internal */
  readonly context: BaseAudioContext;

  constructor(param: globalThis.AudioParam, context: BaseAudioContext) {
    this.param = param;
    this.defaultValue = param.defaultValue;
    this.minValue = param.minValue;
    this.maxValue = param.maxValue;
    this.context = context;
  }

  public get value(): number {
    return Math.min(this.maxValue, Math.max(this.minValue, this.param.value));
  }

  public set value(value: number) {
    this.param.value = value;
  }

  public setValueAtTime(value: number, startTime: number): AudioParam {
    this.param.setValueAtTime(value, startTime);
    return this;
  }

  public linearRampToValueAtTime(value: number, endTime: number): AudioParam {
    this.param.linearRampToValueAtTime(value, endTime);
    return this;
  }

  public exponentialRampToValueAtTime(
    value: number,
    endTime: number
  ): AudioParam {
    this.param.exponentialRampToValueAtTime(value, endTime);
    return this;
  }

  public setTargetAtTime(
    target: number,
    startTime: number,
    timeConstant: number
  ): AudioParam {
    this.param.setTargetAtTime(target, startTime, timeConstant);
    return this;
  }

  public setValueCurveAtTime(
    values: Float32Array,
    startTime: number,
    duration: number
  ): AudioParam {
    this.param.setValueCurveAtTime(values, startTime, duration);
    return this;
  }

  public cancelScheduledValues(cancelTime: number): AudioParam {
    this.param.cancelScheduledValues(cancelTime);
    return this;
  }

  public cancelAndHoldAtTime(cancelTime: number): AudioParam {
    this.param.cancelAndHoldAtTime(cancelTime);
    return this;
  }
}
