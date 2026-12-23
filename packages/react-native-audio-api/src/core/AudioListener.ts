import { IAudioListener } from '../jsi-interfaces';
import { assertFloat32Representable } from '../utils/float32';
import AudioParam from './param/AudioParam';
import type BaseAudioContext from './BaseAudioContext';

/**
 * This interface represents the position and orientation of the person
 * listening to the audio scene. All PannerNode objects spatialize in relation
 * to the BaseAudioContext's listener.
 */
export default class AudioListener {
  private readonly _positionX: AudioParam;
  private readonly _positionY: AudioParam;
  private readonly _positionZ: AudioParam;
  private readonly _forwardX: AudioParam;
  private readonly _forwardY: AudioParam;
  private readonly _forwardZ: AudioParam;
  private readonly _upX: AudioParam;
  private readonly _upY: AudioParam;
  private readonly _upZ: AudioParam;

  /** @internal */
  public readonly context: BaseAudioContext;

  /**
   * Sets the x coordinate position of the audio listener in a 3D Cartesian
   * coordinate space. Defaults to 0.
   */
  get positionX(): AudioParam {
    return this._positionX;
  }
  /**
   * Sets the y coordinate position of the audio listener in a 3D Cartesian
   * coordinate space. Defaults to 0.
   */
  get positionY(): AudioParam {
    return this._positionY;
  }
  /**
   * Sets the z coordinate position of the audio listener in a 3D Cartesian
   * coordinate space. Defaults to 0.
   */
  get positionZ(): AudioParam {
    return this._positionZ;
  }
  /**
   * Sets the x coordinate component of the forward direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  get forwardX(): AudioParam {
    return this._forwardX;
  }
  /**
   * Sets the y coordinate component of the forward direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  get forwardY(): AudioParam {
    return this._forwardY;
  }
  /**
   * Sets the z coordinate component of the forward direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to -1.
   */
  get forwardZ(): AudioParam {
    return this._forwardZ;
  }
  /**
   * Sets the x coordinate component of the up direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  get upX(): AudioParam {
    return this._upX;
  }
  /**
   * Sets the y coordinate component of the up direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 1.
   */
  get upY(): AudioParam {
    return this._upY;
  }
  /**
   * Sets the z coordinate component of the up direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  get upZ(): AudioParam {
    return this._upZ;
  }

  /**
   * @internal Each context creates its only listener; read it from
   * `context.listener`.
   */
  public constructor(context: BaseAudioContext, listener: IAudioListener) {
    this.context = context;

    this._positionX = new AudioParam(listener.positionX, context);
    this._positionY = new AudioParam(listener.positionY, context);
    this._positionZ = new AudioParam(listener.positionZ, context);
    this._forwardX = new AudioParam(listener.forwardX, context);
    this._forwardY = new AudioParam(listener.forwardY, context);
    this._forwardZ = new AudioParam(listener.forwardZ, context);
    this._upX = new AudioParam(listener.upX, context);
    this._upY = new AudioParam(listener.upY, context);
    this._upZ = new AudioParam(listener.upZ, context);
  }

  /**
   * Equivalent to setting `positionX.value`, `positionY.value` and
   * `positionZ.value` directly with the given `x`, `y` and `z` values.
   *
   * @deprecated This method is DEPRECATED. Set `positionX`, `positionY` and
   *   `positionZ` instead.
   * @param x - The x coordinate of the AudioListener's position.
   * @param y - The y coordinate of the AudioListener's position.
   * @param z - The z coordinate of the AudioListener's position.
   * @throws NotSupportedError if any of the `positionX`, `positionY` or
   *   `positionZ` AudioParams have an automation curve set using
   *   `setValueCurveAtTime()` at the time this method is called.
   * @throws TypeError if any value is not a finite single-precision float.
   * @internal Exists only so upstream Web Platform Tests can call it.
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
   * Equivalent to setting `forwardX.value`, `forwardY.value`, `forwardZ.value`,
   * `upX.value`, `upY.value` and `upZ.value` directly with the given argument
   * values.
   *
   * @deprecated This method is DEPRECATED. Set the `forward*` and `up*`
   *   AudioParams instead.
   * @param forwardX - Forward x direction of the AudioListener.
   * @param forwardY - Forward y direction of the AudioListener.
   * @param forwardZ - Forward z direction of the AudioListener.
   * @param upX - Up x direction of the AudioListener.
   * @param upY - Up y direction of the AudioListener.
   * @param upZ - Up z direction of the AudioListener.
   * @throws NotSupportedError if any of the `forwardX`, `forwardY`, `forwardZ`,
   *   `upX`, `upY` or `upZ` AudioParams have an automation curve set using
   *   `setValueCurveAtTime()` at the time this method is called.
   * @throws TypeError if any value is not a finite single-precision float.
   * @internal Exists only so upstream Web Platform Tests can call it.
   */
  public setOrientation(
    forwardX: number,
    forwardY: number,
    forwardZ: number,
    upX: number,
    upY: number,
    upZ: number
  ): void {
    assertFloat32Representable(forwardX);
    assertFloat32Representable(forwardY);
    assertFloat32Representable(forwardZ);
    assertFloat32Representable(upX);
    assertFloat32Representable(upY);
    assertFloat32Representable(upZ);
    this.forwardX.value = forwardX;
    this.forwardY.value = forwardY;
    this.forwardZ.value = forwardZ;
    this.upX.value = upX;
    this.upY.value = upY;
    this.upZ.value = upZ;
  }
}
