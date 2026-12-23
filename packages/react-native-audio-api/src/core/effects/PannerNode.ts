import { IPannerNode } from '../../jsi-interfaces';
import {
  ChannelCountMode,
  DistanceModelType,
  PannerOptions,
  PanningModelType,
} from '../../types';
import { InvalidStateError, RangeError } from '../../errors';
import {
  PannerOptionsValidator,
  validatePannerChannelCount,
  validatePannerChannelCountMode,
} from '../../utils/validation';
import { assertFloat32Representable } from '../../utils/float32';
import AudioNode from '../AudioNode';
import AudioParam from '../param/AudioParam';
import type BaseAudioContext from '../BaseAudioContext';

export default class PannerNode extends AudioNode {
  get positionX(): AudioParam {
    return this._positionX;
  }
  get positionY(): AudioParam {
    return this._positionY;
  }
  get positionZ(): AudioParam {
    return this._positionZ;
  }
  get orientationX(): AudioParam {
    return this._orientationX;
  }
  get orientationY(): AudioParam {
    return this._orientationY;
  }
  get orientationZ(): AudioParam {
    return this._orientationZ;
  }

  private readonly _positionX: AudioParam;
  private readonly _positionY: AudioParam;
  private readonly _positionZ: AudioParam;
  private readonly _orientationX: AudioParam;
  private readonly _orientationY: AudioParam;
  private readonly _orientationZ: AudioParam;

  constructor(context: BaseAudioContext, options?: PannerOptions) {
    PannerOptionsValidator.validate(options);
    const panner: IPannerNode = context.context.createPanner(options || {});
    super(context, panner);
    this._positionX = new AudioParam(panner.positionX, context);
    this._positionY = new AudioParam(panner.positionY, context);
    this._positionZ = new AudioParam(panner.positionZ, context);
    this._orientationX = new AudioParam(panner.orientationX, context);
    this._orientationY = new AudioParam(panner.orientationY, context);
    this._orientationZ = new AudioParam(panner.orientationZ, context);
  }

  public get panningModel(): PanningModelType {
    return (this.node as IPannerNode).panningModel;
  }

  public set panningModel(value: PanningModelType) {
    (this.node as IPannerNode).panningModel = value;
  }

  public override get channelCount(): number {
    return this.node.channelCount;
  }

  public override set channelCount(value: number) {
    validatePannerChannelCount(value);
    this.node.channelCount = value;
  }

  public override get channelCountMode(): ChannelCountMode {
    return this.node.channelCountMode;
  }

  public override set channelCountMode(value: ChannelCountMode) {
    validatePannerChannelCountMode(value);
    this.node.channelCountMode = value;
  }

  public get distanceModel(): DistanceModelType {
    return (this.node as IPannerNode).distanceModel;
  }

  public set distanceModel(value: DistanceModelType) {
    (this.node as IPannerNode).distanceModel = value;
  }

  public get refDistance(): number {
    return (this.node as IPannerNode).refDistance;
  }

  public set refDistance(value: number) {
    if (value < 0) {
      throw new RangeError('refDistance must be non-negative');
    }
    (this.node as IPannerNode).refDistance = value;
  }

  public get maxDistance(): number {
    return (this.node as IPannerNode).maxDistance;
  }

  public set maxDistance(value: number) {
    if (value <= 0) {
      throw new RangeError('maxDistance must be positive');
    }
    (this.node as IPannerNode).maxDistance = value;
  }

  public get rolloffFactor(): number {
    return (this.node as IPannerNode).rolloffFactor;
  }

  public set rolloffFactor(value: number) {
    if (value < 0) {
      throw new RangeError('rolloffFactor must be non-negative');
    }
    (this.node as IPannerNode).rolloffFactor = value;
  }

  public get coneInnerAngle(): number {
    return (this.node as IPannerNode).coneInnerAngle;
  }

  public set coneInnerAngle(value: number) {
    (this.node as IPannerNode).coneInnerAngle = value;
  }

  public get coneOuterAngle(): number {
    return (this.node as IPannerNode).coneOuterAngle;
  }

  public set coneOuterAngle(value: number) {
    (this.node as IPannerNode).coneOuterAngle = value;
  }

  public get coneOuterGain(): number {
    return (this.node as IPannerNode).coneOuterGain;
  }

  public set coneOuterGain(value: number) {
    if (value < 0 || value > 1) {
      throw new InvalidStateError('coneOuterGain must be between 0 and 1');
    }
    (this.node as IPannerNode).coneOuterGain = value;
  }

  /**
   * @internal Exists only so upstream Web Platform Tests can utilize those
   * Deprecated in spec.
   */
  public setPosition(x: number, y: number, z: number): void {
    assertFloat32Representable(x);
    assertFloat32Representable(y);
    assertFloat32Representable(z);
    this.positionX.value = x;
    this.positionY.value = y;
    this.positionZ.value = z;
  }

  /**
   * @internal Exists only so upstream Web Platform Tests can utilize those
   * Deprecated in spec.
   */
  public setOrientation(x: number, y: number, z: number): void {
    assertFloat32Representable(x);
    assertFloat32Representable(y);
    assertFloat32Representable(z);
    this.orientationX.value = x;
    this.orientationY.value = y;
    this.orientationZ.value = z;
  }
}
