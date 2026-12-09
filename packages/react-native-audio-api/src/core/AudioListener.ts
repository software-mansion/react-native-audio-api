import { IAudioListener } from '../jsi-interfaces';
import { assertFloat32Representable } from '../utils/float32';
import AudioParam from './AudioParam';
import type BaseAudioContext from './BaseAudioContext';

/**
 * This interface represents the position and orientation of the person
 * listening to the audio scene. All PannerNode objects spatialize in relation
 * to the BaseAudioContext's listener.
 */
export default class AudioListener {
  /** The context that owns this listener. */
  public readonly context: BaseAudioContext;

  /**
   * Sets the x coordinate position of the audio listener in a 3D Cartesian
   * coordinate space. Defaults to 0.
   */
  public readonly positionX: AudioParam;
  /**
   * Sets the y coordinate position of the audio listener in a 3D Cartesian
   * coordinate space. Defaults to 0.
   */
  public readonly positionY: AudioParam;
  /**
   * Sets the z coordinate position of the audio listener in a 3D Cartesian
   * coordinate space. Defaults to 0.
   */
  public readonly positionZ: AudioParam;
  /**
   * Sets the x coordinate component of the forward direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  public readonly forwardX: AudioParam;
  /**
   * Sets the y coordinate component of the forward direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  public readonly forwardY: AudioParam;
  /**
   * Sets the z coordinate component of the forward direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to -1.
   */
  public readonly forwardZ: AudioParam;
  /**
   * Sets the x coordinate component of the up direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  public readonly upX: AudioParam;
  /**
   * Sets the y coordinate component of the up direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 1.
   */
  public readonly upY: AudioParam;
  /**
   * Sets the z coordinate component of the up direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  public readonly upZ: AudioParam;

  /**
   * @internal Each context creates its only listener; read it from
   * `context.listener`.
   */
  public constructor(context: BaseAudioContext, listener: IAudioListener) {
    this.context = context;

    this.positionX = new AudioParam(listener.positionX, context);
    this.positionY = new AudioParam(listener.positionY, context);
    this.positionZ = new AudioParam(listener.positionZ, context);
    this.forwardX = new AudioParam(listener.forwardX, context);
    this.forwardY = new AudioParam(listener.forwardY, context);
    this.forwardZ = new AudioParam(listener.forwardZ, context);
    this.upX = new AudioParam(listener.upX, context);
    this.upY = new AudioParam(listener.upY, context);
    this.upZ = new AudioParam(listener.upZ, context);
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
