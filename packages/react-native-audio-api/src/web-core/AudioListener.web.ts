import AudioParam from './AudioParam.web';
import type BaseAudioContext from './BaseAudioContext.web';

type ListenerParamName =
  | 'positionX'
  | 'positionY'
  | 'positionZ'
  | 'forwardX'
  | 'forwardY'
  | 'forwardZ'
  | 'upX'
  | 'upY'
  | 'upZ';

/**
 * This interface represents the position and orientation of the person
 * listening to the audio scene. All PannerNode objects spatialize in relation
 * to the BaseAudioContext's listener.
 */
export default class AudioListener {
  /** The context that owns this listener. */
  public readonly context: BaseAudioContext;

  /** @internal */
  public readonly listener: globalThis.AudioListener;

  /**
   * Sets the x coordinate position of the audio listener in a 3D Cartesian
   * coordinate space. Defaults to 0.
   */
  public get positionX(): AudioParam {
    return this.getParam('positionX');
  }

  /**
   * Sets the y coordinate position of the audio listener in a 3D Cartesian
   * coordinate space. Defaults to 0.
   */
  public get positionY(): AudioParam {
    return this.getParam('positionY');
  }

  /**
   * Sets the z coordinate position of the audio listener in a 3D Cartesian
   * coordinate space. Defaults to 0.
   */
  public get positionZ(): AudioParam {
    return this.getParam('positionZ');
  }

  /**
   * Sets the x coordinate component of the forward direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  public get forwardX(): AudioParam {
    return this.getParam('forwardX');
  }

  /**
   * Sets the y coordinate component of the forward direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  public get forwardY(): AudioParam {
    return this.getParam('forwardY');
  }

  /**
   * Sets the z coordinate component of the forward direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to -1.
   */
  public get forwardZ(): AudioParam {
    return this.getParam('forwardZ');
  }

  /**
   * Sets the x coordinate component of the up direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  public get upX(): AudioParam {
    return this.getParam('upX');
  }

  /**
   * Sets the y coordinate component of the up direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 1.
   */
  public get upY(): AudioParam {
    return this.getParam('upY');
  }

  /**
   * Sets the z coordinate component of the up direction the listener is
   * pointing in 3D Cartesian coordinate space. Defaults to 0.
   */
  public get upZ(): AudioParam {
    return this.getParam('upZ');
  }

  private readonly paramMap = new Map<ListenerParamName, AudioParam>();

  /**
   * @internal Each context creates its only listener; read it from
   * `context.listener`.
   */
  public constructor(
    context: BaseAudioContext,
    listener: globalThis.AudioListener
  ) {
    this.context = context;
    this.listener = listener;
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
   */
  public setPosition(x: number, y: number, z: number): void {
    this.listener.setPosition(x, y, z);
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
   */
  public setOrientation(
    forwardX: number,
    forwardY: number,
    forwardZ: number,
    upX: number,
    upY: number,
    upZ: number
  ): void {
    this.listener.setOrientation(forwardX, forwardY, forwardZ, upX, upY, upZ);
  }

  private getParam(name: ListenerParamName): AudioParam {
    let param = this.paramMap.get(name);
    if (!param) {
      const browserParam = this.listener[name];
      // Firefox case -> return undefined instead of failing to wrap
      if (!browserParam) {
        return undefined as unknown as AudioParam;
      }
      param = new AudioParam(browserParam, this.context);
      this.paramMap.set(name, param);
    }
    return param;
  }
}
