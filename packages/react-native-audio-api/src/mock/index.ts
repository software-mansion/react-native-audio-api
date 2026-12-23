import type {
  AudioContextOptions,
  AudioRecorderCallbackOptions,
  AudioRecorderFileOptions,
  AudioRecorderOptions,
  BiquadFilterType,
  ChannelCountMode,
  ChannelInterpretation,
  ContextState,
  EncodedFileInfo,
  FileInfo,
  FilePresetType,
  OfflineAudioContextOptions,
  OscillatorType,
  OverSampleType,
  Result,
  AnalyserOptions,
  AudioBufferSourceOptions,
  AudioBufferQueueSourceOptions,
  BiquadFilterOptions,
  ChannelMergerOptions,
  ChannelSplitterOptions,
  ConstantSourceOptions,
  ConvolverOptions,
  DelayOptions,
  AudioDecodeStreamOptions,
  DecodeDataInput,
  GainOptions,
  OscillatorOptions,
  PeriodicWaveOptions,
  StereoPannerOptions,
  PannerOptions,
  PanningModelType,
  DistanceModelType,
  WaveShaperOptions,
  IIRFilterOptions,
} from '../types';
import {
  AudioTimestamp,
  AutomationEventType,
  BitDepth,
  FileDirectory,
  FileFormat,
  FlacCompressionLevel,
  IOSAudioQuality,
} from '../types';
import type {
  AudioDeviceInfo,
  AudioDeviceList,
  CommunicationDevice,
  InputDeviceSelection,
  PermissionStatus,
  SystemOptions,
} from '../system/types';
import type {
  OnInterruptionEventType,
  SystemEventCallback,
  SystemEventName,
} from '../events/types';
import type {
  NotificationCallback,
  NotificationEventName,
  PlaybackControlName,
  PlaybackNotificationEventName,
  PlaybackNotificationInfo,
  RecordingNotificationEventName,
  RecordingNotificationInfo,
} from '../system/notification/types';
import { useAudioTagContext } from '../Audio/AudioTagContext';
import type { RefAttributes } from 'react';
import type { AudioTagHandle } from '../core/AudioTagHandle';
import type { AudioProps, AudioTagPlaybackState } from '../Audio/types';
import FilePreset from '../utils/filePresets';
import { toFloat32Array } from '../utils';

/* eslint-disable no-useless-constructor */

const noop = () => {};

class MockEventSubscription {
  public subscriptionId: string = Number(1).toString();

  remove = noop;
}

class MockAudioEventEmitter {
  private listeners: {
    [event: string]: Array<
      (event: Partial<Record<string, unknown>> | undefined) => void
    >;
  } = {};

  addAudioEventListener(
    event: string,
    callback: (event: Partial<Record<string, unknown>> | undefined) => void
  ): MockEventSubscription {
    if (!this.listeners[event]) {
      this.listeners[event] = [];
    }
    this.listeners[event].push(callback);
    const subscription = new MockEventSubscription();

    subscription.remove = () => {
      const index = this.listeners[event]?.indexOf(callback);
      if (index && index > -1) {
        this.listeners[event].splice(index, 1);
      }
    };

    return subscription;
  }

  emit(event: string, data: Record<string, unknown>): void {
    this.listeners[event]?.forEach((callback) => callback(data));
  }
}

class AudioParamMock {
  private _value: number = 0;
  public defaultValue: number = 0;
  public minValue: number = -3.4028235e38;
  public maxValue: number = 3.4028235e38;

  constructor(_audioParam: unknown, _context: BaseAudioContextMock) {}

  get value(): number {
    return this._value;
  }

  set value(newValue: number) {
    this._value = newValue;
  }

  public setValueAtTime(value: number, _startTime: number): AudioParamMock {
    this._value = value;
    return this;
  }

  public linearRampToValueAtTime(
    value: number,
    _endTime: number
  ): AudioParamMock {
    this._value = value;
    return this;
  }

  public exponentialRampToValueAtTime(
    value: number,
    _endTime: number
  ): AudioParamMock {
    this._value = value;
    return this;
  }

  public setTargetAtTime(
    target: number,
    _startTime: number,
    _timeConstant: number
  ): AudioParamMock {
    this._value = target;
    return this;
  }

  public setValueCurveAtTime(
    _values: Float32Array,
    _startTime: number,
    _duration: number
  ): AudioParamMock {
    return this;
  }

  public cancelScheduledValues(_startTime: number): AudioParamMock {
    return this;
  }

  public cancelAndHoldAtTime(_startTime: number): AudioParamMock {
    return this;
  }
}

class AudioBufferMock {
  public sampleRate: number;
  public length: number;
  public duration: number;
  public numberOfChannels: number;

  constructor(options: {
    numberOfChannels: number;
    length: number;
    sampleRate: number;
  }) {
    this.numberOfChannels = options.numberOfChannels;
    this.length = options.length;
    this.sampleRate = options.sampleRate;
    this.duration = options.length / options.sampleRate;
  }

  getChannelData(_channel: number): Float32Array {
    return new Float32Array(this.length);
  }

  copyFromChannel(
    _destination: Float32Array,
    _channelNumber: number,
    _startInChannel?: number
  ): void {}

  copyToChannel(
    _source: Float32Array,
    _channelNumber: number,
    _startInChannel?: number
  ): void {}
}

class AudioNodeMock {
  public context: BaseAudioContextMock;
  public numberOfInputs: number = 1;
  public numberOfOutputs: number = 1;
  public channelCount: number = 2;
  public channelCountMode: ChannelCountMode = 'max';
  public channelInterpretation: ChannelInterpretation = 'speakers';

  constructor(context: BaseAudioContextMock, _node: unknown) {
    this.context = context;
  }

  public connect(
    destination: AudioNodeMock | AudioParamMock,
    output: number = 0,
    input: number = 0
  ): AudioNodeMock | void {
    if (output < 0 || output >= this.numberOfOutputs) {
      throw new IndexSizeErrorMock(
        `The output index provided (${output}) is outside the range [0, ${this.numberOfOutputs})`
      );
    }

    if (destination instanceof AudioParamMock) {
      return;
    }

    if (input < 0 || input >= destination.numberOfInputs) {
      throw new IndexSizeErrorMock(
        `The input index provided (${input}) is outside the range [0, ${destination.numberOfInputs})`
      );
    }

    return destination;
  }

  public disconnect(
    destinationOrOutput?: AudioNodeMock | AudioParamMock | number,
    output?: number,
    input?: number
  ): void {
    if (typeof destinationOrOutput === 'number') {
      if (
        destinationOrOutput < 0 ||
        destinationOrOutput >= this.numberOfOutputs
      ) {
        throw new IndexSizeErrorMock(
          `The output index provided (${destinationOrOutput}) is outside the range [0, ${this.numberOfOutputs})`
        );
      }
      return;
    }

    if (
      output !== undefined &&
      (output < 0 || output >= this.numberOfOutputs)
    ) {
      throw new IndexSizeErrorMock(
        `The output index provided (${output}) is outside the range [0, ${this.numberOfOutputs})`
      );
    }

    if (
      destinationOrOutput instanceof AudioNodeMock &&
      input !== undefined &&
      (input < 0 || input >= destinationOrOutput.numberOfInputs)
    ) {
      throw new IndexSizeErrorMock(
        `The input index provided (${input}) is outside the range [0, ${destinationOrOutput.numberOfInputs})`
      );
    }
  }
}

class AudioScheduledSourceNodeMock extends AudioNodeMock {
  private _onended: ((event: Event) => void) | null = null;

  constructor(context: BaseAudioContextMock, node: unknown) {
    super(context, node);
  }

  public start(_when: number = 0): void {}
  public stop(_when: number = 0): void {}

  public get onended(): ((event: Event) => void) | null {
    return this._onended;
  }

  public set onended(callback: ((event: Event) => void) | null) {
    this._onended = callback;
  }
}

class AnalyserNodeMock extends AudioNodeMock {
  public fftSize: number = 2048;
  public frequencyBinCount: number = 1024;
  public minDecibels: number = -100;
  public maxDecibels: number = -30;
  public smoothingTimeConstant: number = 0.8;

  constructor(context: BaseAudioContextMock, _options?: AnalyserOptions) {
    super(context, {});
  }

  getByteFrequencyData(_array: Uint8Array): void {}
  getByteTimeDomainData(_array: Uint8Array): void {}
  getFloatFrequencyData(_array: Float32Array): void {}
  getFloatTimeDomainData(_array: Float32Array): void {}
}

class GainNodeMock extends AudioNodeMock {
  readonly gain: AudioParamMock;

  constructor(context: BaseAudioContextMock, _options?: GainOptions) {
    super(context, {});
    this.gain = new AudioParamMock({}, context);
    this.gain.value = 1;
  }
}

class DelayNodeMock extends AudioNodeMock {
  readonly delayTime: AudioParamMock;

  constructor(context: BaseAudioContextMock, _options?: DelayOptions) {
    super(context, {});
    this.delayTime = new AudioParamMock({}, context);
    this.delayTime.maxValue = 1;
  }
}

class ChannelMergerNodeMock extends AudioNodeMock {
  constructor(context: BaseAudioContextMock, options?: ChannelMergerOptions) {
    super(context, {});

    if (options?.numberOfInputs !== undefined) {
      const { numberOfInputs } = options;
      if (
        !Number.isInteger(numberOfInputs) ||
        numberOfInputs < 1 ||
        numberOfInputs > 32
      ) {
        throw new IndexSizeErrorMock(
          `The numberOfInputs value (${numberOfInputs}) is outside the range [1, 32]`
        );
      }
    }

    if (options?.channelCount !== undefined && options.channelCount !== 1) {
      throw new InvalidStateErrorMock(
        `ChannelMergerNode channelCount cannot be changed from 1`
      );
    }

    if (
      options?.channelCountMode !== undefined &&
      options.channelCountMode !== 'explicit'
    ) {
      throw new InvalidStateErrorMock(
        `ChannelMergerNode channelCountMode cannot be changed from 'explicit'`
      );
    }

    this.numberOfInputs = options?.numberOfInputs ?? 6;
    this.numberOfOutputs = 1;
    this.channelCount = 1;
    this.channelCountMode = 'explicit';
    this.channelInterpretation = options?.channelInterpretation ?? 'speakers';
  }
}

class ChannelSplitterNodeMock extends AudioNodeMock {
  constructor(context: BaseAudioContextMock, options?: ChannelSplitterOptions) {
    super(context, {});
    const numberOfOutputs = options?.numberOfOutputs ?? 6;

    if (options?.numberOfOutputs !== undefined) {
      if (
        !Number.isInteger(numberOfOutputs) ||
        numberOfOutputs < 1 ||
        numberOfOutputs > 32
      ) {
        throw new IndexSizeErrorMock(
          `The numberOfOutputs value (${numberOfOutputs}) is outside the range [1, 32]`
        );
      }
    }

    if (
      options?.channelCount !== undefined &&
      options.channelCount !== numberOfOutputs
    ) {
      throw new InvalidStateErrorMock(
        `ChannelSplitterNode channelCount cannot be changed from ${numberOfOutputs}`
      );
    }

    if (
      options?.channelCountMode !== undefined &&
      options.channelCountMode !== 'explicit'
    ) {
      throw new InvalidStateErrorMock(
        `ChannelSplitterNode channelCountMode cannot be changed from 'explicit'`
      );
    }

    if (
      options?.channelInterpretation !== undefined &&
      options.channelInterpretation !== 'discrete'
    ) {
      throw new InvalidStateErrorMock(
        `ChannelSplitterNode channelInterpretation cannot be changed from 'discrete'`
      );
    }

    this.numberOfInputs = 1;
    this.numberOfOutputs = numberOfOutputs;
    this.channelCount = numberOfOutputs;
    this.channelCountMode = 'explicit';
    this.channelInterpretation = 'discrete';
  }
}

class BiquadFilterNodeMock extends AudioNodeMock {
  private _type: BiquadFilterType = 'lowpass';
  readonly frequency: AudioParamMock;
  readonly detune: AudioParamMock;
  readonly Q: AudioParamMock;
  readonly gain: AudioParamMock;

  constructor(context: BaseAudioContextMock, _options?: BiquadFilterOptions) {
    super(context, {});
    this.frequency = new AudioParamMock({}, context);
    this.detune = new AudioParamMock({}, context);
    this.Q = new AudioParamMock({}, context);
    this.gain = new AudioParamMock({}, context);

    this.frequency.value = 350;
    this.Q.value = 1;
    this.gain.value = 0;
  }

  get type(): BiquadFilterType {
    return this._type;
  }

  set type(value: BiquadFilterType) {
    this._type = value;
  }

  getFrequencyResponse(
    _frequencyHz: Float32Array,
    _magResponse: Float32Array,
    _phaseResponse: Float32Array
  ): void {}
}

class ConvolverNodeMock extends AudioNodeMock {
  private _buffer: AudioBufferMock | null = null;
  public normalize: boolean = true;

  constructor(context: BaseAudioContextMock, _options?: ConvolverOptions) {
    super(context, {});
  }

  get buffer(): AudioBufferMock | null {
    return this._buffer;
  }

  set buffer(value: AudioBufferMock | null) {
    this._buffer = value;
  }
}

class WaveShaperNodeMock extends AudioNodeMock {
  private _curve: Float32Array | null = null;
  private _oversample: OverSampleType = 'none';
  private curveWasSet = false;

  constructor(context: BaseAudioContextMock, options?: WaveShaperOptions) {
    super(context, {});
    if (options?.curve) {
      this._curve = toFloat32Array(options.curve);
      this.curveWasSet = true;
    }
    if (options?.oversample) {
      this._oversample = options.oversample;
    }
  }

  get curve(): Float32Array | null {
    return this._curve;
  }

  set curve(value: Float32Array | null) {
    if (value !== null) {
      if (this.curveWasSet) {
        throw new InvalidStateErrorMock(
          'The curve can only be set once and cannot be changed afterwards.'
        );
      }
      if (value.length < 2) {
        throw new InvalidStateErrorMock(
          'The curve must have at least two values if not null.'
        );
      }
      this.curveWasSet = true;
    }
    this._curve = value;
  }

  get oversample(): OverSampleType {
    return this._oversample;
  }

  set oversample(value: OverSampleType) {
    this._oversample = value;
  }
}

class IIRFilterNodeMock extends AudioNodeMock {
  constructor(context: BaseAudioContextMock, _options: IIRFilterOptions) {
    super(context, {});
  }

  getFrequencyResponse(
    _frequencyArray: Float32Array,
    _magResponseOutput: Float32Array,
    _phaseResponseOutput: Float32Array
  ): void {}
}

class StereoPannerNodeMock extends AudioNodeMock {
  readonly pan: AudioParamMock;

  constructor(context: BaseAudioContextMock, _options?: StereoPannerOptions) {
    super(context, {});
    this.pan = new AudioParamMock({}, context);
  }
}

class PannerNodeMock extends AudioNodeMock {
  readonly positionX: AudioParamMock;
  readonly positionY: AudioParamMock;
  readonly positionZ: AudioParamMock;
  readonly orientationX: AudioParamMock;
  readonly orientationY: AudioParamMock;
  readonly orientationZ: AudioParamMock;
  private _panningModel: PanningModelType = 'equalpower';
  private _distanceModel: DistanceModelType = 'inverse';
  private _refDistance = 1;
  private _maxDistance = 10000;
  private _rolloffFactor = 1;
  private _coneInnerAngle = 360;
  private _coneOuterAngle = 360;
  private _coneOuterGain = 0;

  constructor(context: BaseAudioContextMock, options?: PannerOptions) {
    super(context, {});
    this.positionX = new AudioParamMock({}, context);
    this.positionY = new AudioParamMock({}, context);
    this.positionZ = new AudioParamMock({}, context);
    this.orientationX = new AudioParamMock({}, context);
    this.orientationY = new AudioParamMock({}, context);
    this.orientationZ = new AudioParamMock({}, context);
    this.orientationX.value = 1;

    if (options?.panningModel !== undefined) {
      this._panningModel = options.panningModel;
    }
    if (options?.distanceModel !== undefined) {
      this._distanceModel = options.distanceModel;
    }
    if (options?.positionX !== undefined) {
      this.positionX.value = options.positionX;
    }
    if (options?.positionY !== undefined) {
      this.positionY.value = options.positionY;
    }
    if (options?.positionZ !== undefined) {
      this.positionZ.value = options.positionZ;
    }
    if (options?.orientationX !== undefined) {
      this.orientationX.value = options.orientationX;
    }
    if (options?.orientationY !== undefined) {
      this.orientationY.value = options.orientationY;
    }
    if (options?.orientationZ !== undefined) {
      this.orientationZ.value = options.orientationZ;
    }
    if (options?.refDistance !== undefined) {
      this._refDistance = options.refDistance;
    }
    if (options?.maxDistance !== undefined) {
      this._maxDistance = options.maxDistance;
    }
    if (options?.rolloffFactor !== undefined) {
      this._rolloffFactor = options.rolloffFactor;
    }
    if (options?.coneInnerAngle !== undefined) {
      this._coneInnerAngle = options.coneInnerAngle;
    }
    if (options?.coneOuterAngle !== undefined) {
      this._coneOuterAngle = options.coneOuterAngle;
    }
    if (options?.coneOuterGain !== undefined) {
      this._coneOuterGain = options.coneOuterGain;
    }
  }

  get panningModel(): PanningModelType {
    return this._panningModel;
  }

  set panningModel(value: PanningModelType) {
    this._panningModel = value;
  }

  get distanceModel(): DistanceModelType {
    return this._distanceModel;
  }

  set distanceModel(value: DistanceModelType) {
    this._distanceModel = value;
  }

  get refDistance(): number {
    return this._refDistance;
  }

  set refDistance(value: number) {
    this._refDistance = value;
  }

  get maxDistance(): number {
    return this._maxDistance;
  }

  set maxDistance(value: number) {
    this._maxDistance = value;
  }

  get rolloffFactor(): number {
    return this._rolloffFactor;
  }

  set rolloffFactor(value: number) {
    this._rolloffFactor = value;
  }

  get coneInnerAngle(): number {
    return this._coneInnerAngle;
  }

  set coneInnerAngle(value: number) {
    this._coneInnerAngle = value;
  }

  get coneOuterAngle(): number {
    return this._coneOuterAngle;
  }

  set coneOuterAngle(value: number) {
    this._coneOuterAngle = value;
  }

  get coneOuterGain(): number {
    return this._coneOuterGain;
  }

  set coneOuterGain(value: number) {
    this._coneOuterGain = value;
  }
}

class OscillatorNodeMock extends AudioScheduledSourceNodeMock {
  private _type: OscillatorType = 'sine';
  readonly frequency: AudioParamMock;
  readonly detune: AudioParamMock;

  constructor(context: BaseAudioContextMock, _options?: OscillatorOptions) {
    super(context, {});
    this.frequency = new AudioParamMock({}, context);
    this.detune = new AudioParamMock({}, context);
    this.frequency.value = 440;
  }

  get type(): OscillatorType {
    return this._type;
  }

  set type(value: OscillatorType) {
    this._type = value;
  }

  public setPeriodicWave(_wave: PeriodicWaveMock): void {}
}

class ConstantSourceNodeMock extends AudioScheduledSourceNodeMock {
  readonly offset: AudioParamMock;

  constructor(context: BaseAudioContextMock, _options?: ConstantSourceOptions) {
    super(context, {});
    this.offset = new AudioParamMock({}, context);
    this.offset.value = 1;
  }
}

class AudioBufferBaseSourceNodeMock extends AudioScheduledSourceNodeMock {
  readonly playbackRate: AudioParamMock;
  readonly detune: AudioParamMock;
  public onpositionchanged: ((event: { value: number }) => void) | null = null;
  public onpositionchangedInterval: number = 100;

  constructor(context: BaseAudioContextMock) {
    super(context, {});
    this.playbackRate = new AudioParamMock({}, context);
    this.playbackRate.value = 1;
    this.detune = new AudioParamMock({}, context);
  }

  getLatency(): number {
    return 0;
  }
}

class AudioBufferSourceNodeMock extends AudioBufferBaseSourceNodeMock {
  private _buffer: AudioBufferMock | null = null;
  private _loop: boolean = false;
  private _loopStart: number = 0;
  private _loopEnd: number = 0;
  public loopSkip: boolean = false;
  public onloopended: ((event: object) => void) | null = null;

  constructor(
    context: BaseAudioContextMock,
    _options?: AudioBufferSourceOptions
  ) {
    super(context);
  }

  get buffer(): AudioBufferMock | null {
    return this._buffer;
  }

  set buffer(value: AudioBufferMock | null) {
    this._buffer = value;
  }

  get loop(): boolean {
    return this._loop;
  }

  set loop(value: boolean) {
    this._loop = value;
  }

  get loopStart(): number {
    return this._loopStart;
  }

  set loopStart(value: number) {
    this._loopStart = value;
  }

  get loopEnd(): number {
    return this._loopEnd;
  }

  set loopEnd(value: number) {
    this._loopEnd = value;
  }
}

class AudioBufferQueueSourceNodeMock extends AudioBufferBaseSourceNodeMock {
  private _onbufferended: ((event: { bufferId: string }) => void) | null = null;
  private eventEmitter = new MockAudioEventEmitter();

  constructor(
    context: BaseAudioContextMock,
    _options?: AudioBufferQueueSourceOptions
  ) {
    super(context);
  }

  enqueueBuffer(_buffer: AudioBufferMock): string {
    return Math.random().toString(36).substr(2, 9);
  }

  dequeueBuffer(_bufferId: string): void {}
  clearBuffers(): void {}
  pause(): void {}
  resume(_when: number = 0): void {}

  get onbufferended(): ((event: { bufferId: string }) => void) | null {
    return this._onbufferended;
  }

  set onbufferended(callback: ((event: { bufferId: string }) => void) | null) {
    this._onbufferended = callback;
  }
}

class MediaElementAudioSourceNodeMock extends AudioNodeMock {
  readonly mediaElement: HTMLMediaElement | AudioNodeMock;

  constructor(
    context: BaseAudioContextMock,
    mediaElement: HTMLMediaElement | AudioNodeMock
  ) {
    super(context, {});
    this.mediaElement = mediaElement;
    this.numberOfInputs = 0;
  }
}

class PeriodicWaveMock {
  constructor(_context: BaseAudioContextMock, _options?: PeriodicWaveOptions) {}
}

class AudioDestinationNodeMock extends AudioNodeMock {
  constructor(context: BaseAudioContextMock) {
    super(context, {});
    this.numberOfOutputs = 1;
  }
}

class AudioListenerMock {
  public positionX: AudioParamMock;
  public positionY: AudioParamMock;
  public positionZ: AudioParamMock;
  public forwardX: AudioParamMock;
  public forwardY: AudioParamMock;
  public forwardZ: AudioParamMock;
  public upX: AudioParamMock;
  public upY: AudioParamMock;
  public upZ: AudioParamMock;

  constructor(context: BaseAudioContextMock) {
    this.positionX = new AudioParamMock(null, context);
    this.positionY = new AudioParamMock(null, context);
    this.positionZ = new AudioParamMock(null, context);
    this.forwardX = new AudioParamMock(null, context);
    this.forwardY = new AudioParamMock(null, context);
    this.forwardZ = new AudioParamMock(null, context);
    this.forwardZ.value = -1;
    this.upX = new AudioParamMock(null, context);
    this.upY = new AudioParamMock(null, context);
    this.upY.value = 1;
    this.upZ = new AudioParamMock(null, context);
  }
}

class BaseAudioContextMock {
  public destination: AudioDestinationNodeMock;
  public listener: AudioListenerMock;
  private _sampleRate: number = 44100;
  private _currentTime: number = 0;
  protected _state: ContextState = 'running';

  constructor(options?: AudioContextOptions) {
    this.destination = new AudioDestinationNodeMock(this);
    this.listener = new AudioListenerMock(this);
    if (options?.sampleRate) {
      this._sampleRate = options.sampleRate;
    }
  }

  get currentTime(): number {
    return this._currentTime;
  }

  get sampleRate(): number {
    return this._sampleRate;
  }

  get state(): ContextState {
    return this._state;
  }

  public onstatechange: (() => void) | null = null;

  createBuffer(
    numberOfChannels: number,
    length: number,
    sampleRate: number
  ): AudioBufferMock {
    return new AudioBufferMock({ numberOfChannels, length, sampleRate });
  }

  createPeriodicWave(
    _real?: Float32Array,
    _imag?: Float32Array,
    _constraints?: { disableNormalization?: boolean }
  ): PeriodicWaveMock {
    return new PeriodicWaveMock(this);
  }

  decodeAudioData(_audioData: ArrayBuffer): Promise<AudioBufferMock> {
    return Promise.resolve(
      new AudioBufferMock({
        numberOfChannels: 2,
        length: 44100,
        sampleRate: 44100,
      })
    );
  }

  createAnalyser(options?: AnalyserOptions): AnalyserNodeMock {
    return new AnalyserNodeMock(this, options);
  }

  createBiquadFilter(options?: BiquadFilterOptions): BiquadFilterNodeMock {
    return new BiquadFilterNodeMock(this, options);
  }

  createBufferSource(
    options?: AudioBufferSourceOptions
  ): AudioBufferSourceNodeMock {
    return new AudioBufferSourceNodeMock(this, options);
  }

  createChannelMerger(numberOfInputs?: number): ChannelMergerNodeMock {
    return new ChannelMergerNodeMock(
      this,
      numberOfInputs !== undefined ? { numberOfInputs } : undefined
    );
  }

  createChannelSplitter(numberOfOutputs?: number): ChannelSplitterNodeMock {
    return new ChannelSplitterNodeMock(
      this,
      numberOfOutputs !== undefined ? { numberOfOutputs } : undefined
    );
  }

  createConstantSource(
    options?: ConstantSourceOptions
  ): ConstantSourceNodeMock {
    return new ConstantSourceNodeMock(this, options);
  }

  createConvolver(options?: ConvolverOptions): ConvolverNodeMock {
    return new ConvolverNodeMock(this, options);
  }

  createDelay(options?: DelayOptions): DelayNodeMock {
    return new DelayNodeMock(this, options);
  }

  createGain(options?: GainOptions): GainNodeMock {
    return new GainNodeMock(this, options);
  }

  createOscillator(options?: OscillatorOptions): OscillatorNodeMock {
    return new OscillatorNodeMock(this, options);
  }

  createStereoPanner(options?: StereoPannerOptions): StereoPannerNodeMock {
    return new StereoPannerNodeMock(this, options);
  }

  createPanner(options?: PannerOptions): PannerNodeMock {
    return new PannerNodeMock(this, options);
  }

  createWaveShaper(options?: WaveShaperOptions): WaveShaperNodeMock {
    return new WaveShaperNodeMock(this, options);
  }

  createIIRFilter(
    feedforward: number[],
    feedback: number[]
  ): IIRFilterNodeMock {
    return new IIRFilterNodeMock(this, { feedforward, feedback });
  }

  decodePCMInBase64(
    base64String: string,
    inputSampleRate: number,
    inputChannelCount: number,
    isInterleaved: boolean = true
  ): Promise<AudioBufferMock> {
    return decodePCMInBase64(
      base64String,
      inputSampleRate,
      inputChannelCount,
      isInterleaved
    );
  }

  createBufferQueueSource(
    options?: AudioBufferQueueSourceOptions
  ): AudioBufferQueueSourceNodeMock {
    return new AudioBufferQueueSourceNodeMock(this, options);
  }
}

class AudioContextMock extends BaseAudioContextMock {
  constructor(options?: AudioContextOptions) {
    super(options);
  }

  get baseLatency(): number {
    return 0.005;
  }

  get outputLatency(): number {
    return 0.01;
  }

  getOutputTimestamp(): AudioTimestamp {
    return { contextTime: 0, performanceTime: 0 };
  }

  close(): Promise<void> {
    this._state = 'closed';
    return Promise.resolve();
  }

  resume(): Promise<void> {
    this._state = 'running';
    return Promise.resolve();
  }

  suspend(): Promise<void> {
    this._state = 'suspended';
    return Promise.resolve();
  }

  onerror: (() => void) | null = null;

  createMediaElementSource(
    mediaElement: HTMLMediaElement | AudioNodeMock
  ): MediaElementAudioSourceNodeMock {
    return new MediaElementAudioSourceNodeMock(this, mediaElement);
  }
}

class OfflineAudioContextMock extends BaseAudioContextMock {
  public readonly length: number;
  private readonly numberOfChannels: number;
  public oncomplete:
    | ((event: {
        type: 'complete';
        target: OfflineAudioContextMock;
        renderedBuffer: AudioBufferMock;
      }) => void)
    | null = null;

  constructor(options: OfflineAudioContextOptions);
  constructor(numberOfChannels: number, length: number, sampleRate: number);
  constructor(
    arg0: OfflineAudioContextOptions | number,
    arg1?: number,
    arg2?: number
  ) {
    const options =
      typeof arg0 === 'object'
        ? arg0
        : { numberOfChannels: arg0, length: arg1 ?? 0, sampleRate: arg2 ?? 0 };
    super({ sampleRate: options.sampleRate });
    this.length = options.length;
    this.numberOfChannels = options.numberOfChannels ?? 1;
  }

  startRendering(): Promise<AudioBufferMock> {
    const renderedBuffer = new AudioBufferMock({
      numberOfChannels: this.numberOfChannels,
      length: this.length,
      sampleRate: this.sampleRate,
    });
    this._state = 'closed';
    setTimeout(() => {
      this.oncomplete?.({ type: 'complete', target: this, renderedBuffer });
    });
    return Promise.resolve(renderedBuffer);
  }

  resume(): Promise<void> {
    return Promise.resolve();
  }

  suspend(_suspendTime: number): Promise<void> {
    return Promise.resolve();
  }
}

class AudioConsumerMock {
  constructor(_consumer?: unknown) {}
}

class AudioRecorderMock {
  private static lastCreated: AudioRecorderMock | null = null;

  private _isRecording: boolean = false;
  private _isPaused: boolean = false;
  private _currentDuration: number = 0;
  private _options: AudioRecorderFileOptions | null = null;
  private eventEmitter = new MockAudioEventEmitter();
  private onAudioReadySubscription: MockEventSubscription | null = null;
  private onErrorSubscription: MockEventSubscription | null = null;
  private consumers = new Set<AudioConsumerMock>();

  // Options only configure the native capture chain, so the mock ignores them.
  constructor(_options?: AudioRecorderOptions) {
    AudioRecorderMock.lastCreated = this;
  }

  static isRecordingOngoing(): boolean {
    const recorder = AudioRecorderMock.lastCreated;
    return recorder != null && (recorder._isRecording || recorder._isPaused);
  }

  static isRecordingInterrupted(): boolean {
    return false;
  }

  static observeRecordingInterruptions(
    _callback: ((event: OnInterruptionEventType) => void) | null
  ): void {}

  static consumeLastRecordingResult(): FileInfo | null {
    return null;
  }

  enableFileOutput(options?: AudioRecorderFileOptions): void {
    this._options = options || {};
  }

  get options(): AudioRecorderFileOptions | null {
    return this._options;
  }

  disableFileOutput(): Promise<void> {
    this._options = null;
    return Promise.resolve();
  }

  start(): Promise<void> {
    this._isRecording = true;
    this._isPaused = false;
    return Promise.resolve();
  }

  stop(): Promise<FileInfo> {
    this._isRecording = false;
    this._isPaused = false;
    this._currentDuration = 0;
    return Promise.resolve({
      paths: ['/mock/path/recording.m4a'],
      size: 12345,
      duration: 5.0,
    });
  }

  pause(): Promise<void> {
    this._isPaused = true;
    return Promise.resolve();
  }

  resume(): Promise<void> {
    this._isPaused = false;
    return Promise.resolve();
  }

  connect(
    _context: BaseAudioContextMock,
    destination: AudioNodeMock
  ): AudioNodeMock {
    return destination;
  }

  disconnect(): void {}

  onAudioReady(
    _options: AudioRecorderCallbackOptions,
    callback: (event: Partial<Record<string, unknown>> | undefined) => void
  ): void {
    if (this.onAudioReadySubscription) {
      this.onAudioReadySubscription.remove();
    }

    this.onAudioReadySubscription = this.eventEmitter.addAudioEventListener(
      'audioReady',
      callback
    );
  }

  clearOnAudioReady(): void {
    if (this.onAudioReadySubscription) {
      this.onAudioReadySubscription.remove();
      this.onAudioReadySubscription = null;
    }
  }

  addConsumer(consumer: AudioConsumerMock): void {
    if (this.consumers.has(consumer)) {
      throw new InvalidStateErrorMock(
        'AudioRecorder.addConsumer failed: Recorder consumer is already added.'
      );
    }
    this.consumers.add(consumer);
  }

  removeConsumer(consumer: AudioConsumerMock): void {
    this.consumers.delete(consumer);
  }

  isRecording(): boolean {
    return this._isRecording;
  }

  isPaused(): boolean {
    return this._isPaused;
  }

  getCurrentDuration(): number {
    return this._currentDuration;
  }

  get clock(): { readonly currentDuration: number } {
    return { currentDuration: this._currentDuration };
  }

  get inputLatency(): number {
    return 0.01;
  }

  onError(
    callback: (error: Record<string, unknown> | undefined) => void
  ): void {
    if (this.onErrorSubscription) {
      this.onErrorSubscription.remove();
    }

    this.onErrorSubscription = this.eventEmitter.addAudioEventListener(
      'recorderError',
      callback
    );
  }

  clearOnError(): void {
    if (this.onErrorSubscription) {
      this.onErrorSubscription.remove();
      this.onErrorSubscription = null;
    }
  }
}

const decodeAudioData = (_audioData: ArrayBuffer): Promise<AudioBufferMock> => {
  return Promise.resolve(
    new AudioBufferMock({
      numberOfChannels: 2,
      length: 44100,
      sampleRate: 44100,
    })
  );
};

/** Hands out the one second of silence the mocked `decodeAudioData` returns. */
class AudioDecodeStreamMock {
  public readonly sampleRate: number;
  public readonly numberOfChannels: number = 2;
  public readonly duration: number = 1;

  private position: number = 0;
  private closed: boolean = false;

  constructor(sampleRate: number = 44100) {
    this.sampleRate = sampleRate;
  }

  private get length(): number {
    return this.duration * this.sampleRate;
  }

  read(frameCount: number): Promise<AudioBufferMock | null> {
    if (!Number.isSafeInteger(frameCount) || frameCount <= 0) {
      return Promise.reject(
        new globalThis.RangeError(
          `frameCount must be a positive integer: ${frameCount}`
        )
      );
    }
    if (this.closed) {
      return Promise.reject(
        new AudioApiErrorMock('Cannot read from a closed decode stream')
      );
    }

    const length = Math.min(frameCount, this.length - this.position);
    if (length <= 0) {
      return Promise.resolve(null);
    }

    this.position += length;
    return Promise.resolve(
      new AudioBufferMock({
        numberOfChannels: this.numberOfChannels,
        length,
        sampleRate: this.sampleRate,
      })
    );
  }

  seek(seconds: number): Promise<void> {
    if (!Number.isFinite(seconds) || seconds < 0) {
      return Promise.reject(
        new globalThis.RangeError(
          `seconds must be a non-negative finite number: ${seconds}`
        )
      );
    }
    if (this.closed) {
      return Promise.reject(
        new AudioApiErrorMock('Cannot seek in a closed decode stream')
      );
    }

    this.position = Math.min(
      Math.round(seconds * this.sampleRate),
      this.length
    );
    return Promise.resolve();
  }

  close(): void {
    this.closed = true;
  }
}

const openAudioDecodeStream = (
  _input: DecodeDataInput,
  options?: AudioDecodeStreamOptions
): Promise<AudioDecodeStreamMock> => {
  const sampleRate = options?.sampleRate;
  if (
    sampleRate !== undefined &&
    (!Number.isFinite(sampleRate) || sampleRate < 3000 || sampleRate > 768000)
  ) {
    return Promise.reject(
      new globalThis.RangeError(
        `sampleRate must be a number in [3000, 768000]: ${sampleRate}`
      )
    );
  }
  return Promise.resolve(new AudioDecodeStreamMock(sampleRate));
};

const decodePCMInBase64 = (
  _base64String: string,
  inputSampleRate: number = 44100,
  inputChannelCount: number = 2,
  _isInterleaved: boolean = true
): Promise<AudioBufferMock> => {
  return Promise.resolve(
    new AudioBufferMock({
      numberOfChannels: inputChannelCount,
      length: inputSampleRate,
      sampleRate: inputSampleRate,
    })
  );
};

const getAudioDuration = (_input: DecodeDataInput): Promise<number> => {
  if (_input instanceof ArrayBuffer) {
    return Promise.resolve(1);
  }

  if (
    typeof _input === 'string' &&
    _input.startsWith('data:audio/') &&
    _input.includes(';base64,')
  ) {
    return Promise.reject(
      new AudioApiErrorMock(
        'Base64 source decoding is not currently supported, to decode raw PCM base64 strings use decodePCMInBase64 method.'
      )
    );
  }

  if (typeof _input === 'string' && _input.startsWith('blob:')) {
    return Promise.reject(
      new AudioApiErrorMock(
        'Data Blob string decoding is not currently supported.'
      )
    );
  }

  return Promise.resolve(1);
};

const changePlaybackSpeed = (
  buffer: AudioBufferMock,
  _speed: number
): Promise<AudioBufferMock> => {
  return Promise.resolve(buffer);
};

const concatAudioFiles = (
  inputPaths: string[],
  outputPath: string
): Promise<string> => {
  if (!Array.isArray(inputPaths) || inputPaths.length === 0) {
    return Promise.reject(
      new AudioApiErrorMock(
        'concatAudioFiles requires at least one input path.'
      )
    );
  }

  if (inputPaths.some((inputPath) => typeof inputPath !== 'string')) {
    return Promise.reject(
      new TypeError('concatAudioFiles input paths must be strings.')
    );
  }

  if (typeof outputPath !== 'string' || outputPath.length === 0) {
    return Promise.reject(
      new AudioApiErrorMock('concatAudioFiles requires an output path.')
    );
  }

  return Promise.resolve(outputPath);
};

const encodeAudioData = (
  input: AudioBufferMock | AudioBufferMock[],
  _options?: unknown
): Promise<EncodedFileInfo> => {
  if (Array.isArray(input) && input.length === 0) {
    return Promise.reject(
      new AudioApiErrorMock(
        'encodeAudioData requires at least one AudioBuffer.'
      )
    );
  }

  return Promise.resolve({
    path: 'file:///mock/AudioAPI/encoded.m4a',
    size: 0,
    duration: 0,
  });
};

let mockSystemVolumeValue = 0.5;

// Native exports AudioManager and the notification managers as instances.
class AudioManagerMock {
  getDevicePreferredSampleRate(): number {
    return 44100;
  }

  setAudioSessionActivity(_enabled: boolean): Promise<void> {
    return Promise.resolve();
  }

  setSystemOptions(_options: SystemOptions): void {}
  disableSessionManagement(): void {}
  observeAudioInterruptions(_param: unknown): void {}
  activelyReclaimSession(_enabled: boolean): void {}
  observeVolumeChanges(_enabled: boolean): void {}

  getSystemVolume(): number {
    return mockSystemVolumeValue;
  }

  addSystemEventListener<Name extends SystemEventName>(
    _name: Name,
    _callback: SystemEventCallback<Name>
  ): { remove: () => void } {
    return { remove: noop };
  }

  requestRecordingPermissions(): Promise<PermissionStatus> {
    return Promise.resolve('Granted');
  }

  checkRecordingPermissions(): Promise<PermissionStatus> {
    return Promise.resolve('Granted');
  }

  requestNotificationPermissions(): Promise<PermissionStatus> {
    return Promise.resolve('Granted');
  }

  checkNotificationPermissions(): Promise<PermissionStatus> {
    return Promise.resolve('Granted');
  }

  getDevicesInfo(): Promise<{
    availableInputs: AudioDeviceList;
    availableOutputs: AudioDeviceList;
    currentInputs: AudioDeviceList;
    currentOutputs: AudioDeviceList;
  }> {
    return Promise.resolve({
      availableInputs: [],
      availableOutputs: [],
      currentInputs: [],
      currentOutputs: [],
    });
  }

  setInputDevice(_deviceId: InputDeviceSelection): Promise<void> {
    return Promise.resolve();
  }

  setCommunicationDevice(_device: CommunicationDevice): Promise<void> {
    return Promise.resolve();
  }

  getCommunicationDevice(): Promise<AudioDeviceInfo | null> {
    return Promise.resolve(null);
  }
}

class NotificationManagerMock<
  TShowOptions,
  TEventName extends NotificationEventName,
> {
  private active = false;

  show(_info: TShowOptions): Promise<void> {
    this.active = true;
    return Promise.resolve();
  }

  hide(): Promise<void> {
    this.active = false;
    return Promise.resolve();
  }

  isActive(): Promise<boolean> {
    return Promise.resolve(this.active);
  }

  addEventListener<T extends TEventName>(
    _eventName: T,
    _callback: NotificationCallback<T>
  ): { remove: () => void } {
    return { remove: noop };
  }
}

class PlaybackNotificationManagerMock extends NotificationManagerMock<
  PlaybackNotificationInfo,
  PlaybackNotificationEventName
> {
  enableControl(
    _control: PlaybackControlName,
    _enabled: boolean
  ): Promise<void> {
    return Promise.resolve();
  }
}

class RecordingNotificationManagerMock extends NotificationManagerMock<
  RecordingNotificationInfo,
  RecordingNotificationEventName
> {}

const useSystemVolume = (): number => mockSystemVolumeValue;

const useAudioInput = (): {
  availableInputs: AudioDeviceList;
  currentInput: AudioDeviceInfo | null;
  selectInput: (device: AudioDeviceInfo | 'default') => Promise<void>;
} => ({
  availableInputs: [],
  currentInput: null,
  selectInput: () => Promise.resolve(),
});

const Audio = (_props: AudioProps & RefAttributes<AudioTagHandle>): null =>
  null;
const AudioControls = (_props: Record<string, unknown>): null => null;

const isPlaybackActive = (state: AudioTagPlaybackState): boolean =>
  state === 'playing' || state === 'buffering';

const LoadCustomWasm = (_pathPrefix?: string): Promise<void> =>
  Promise.resolve();
const setMockSystemVolume = (volume: number): void => {
  mockSystemVolumeValue = volume;
};

class NotSupportedErrorMock extends Error {
  constructor(message: string) {
    super(message);
    this.name = 'NotSupportedError';
  }
}

class InvalidAccessErrorMock extends Error {
  constructor(message: string) {
    super(message);
    this.name = 'InvalidAccessError';
  }
}

class InvalidStateErrorMock extends Error {
  constructor(message: string) {
    super(message);
    this.name = 'InvalidStateError';
  }
}

class IndexSizeErrorMock extends Error {
  constructor(message: string) {
    super(message);
    this.name = 'IndexSizeError';
  }
}

class AudioApiErrorMock extends Error {
  constructor(message: string) {
    super(message);
    this.name = 'AudioApiError';
  }
}

// Export classes with original API names (for compatibility)
export const AnalyserNode = AnalyserNodeMock;
export const AudioBuffer = AudioBufferMock;
export const AudioConsumer = AudioConsumerMock;
export const AudioDecodeStream = AudioDecodeStreamMock;
export const AudioBufferQueueSourceNode = AudioBufferQueueSourceNodeMock;
export const AudioBufferSourceNode = AudioBufferSourceNodeMock;
export const AudioContext = AudioContextMock;
export const AudioDestinationNode = AudioDestinationNodeMock;
export const AudioListener = AudioListenerMock;
export const AudioNode = AudioNodeMock;
export const AudioParam = AudioParamMock;
export const AudioRecorder = AudioRecorderMock;
export const AudioScheduledSourceNode = AudioScheduledSourceNodeMock;
export const BaseAudioContext = BaseAudioContextMock;
export const BiquadFilterNode = BiquadFilterNodeMock;
export const ChannelMergerNode = ChannelMergerNodeMock;
export const ChannelSplitterNode = ChannelSplitterNodeMock;
export const ConstantSourceNode = ConstantSourceNodeMock;
export const ConvolverNode = ConvolverNodeMock;
export const DelayNode = DelayNodeMock;
export const GainNode = GainNodeMock;
export const MediaElementAudioSourceNode = MediaElementAudioSourceNodeMock;
export const OfflineAudioContext = OfflineAudioContextMock;
export const OscillatorNode = OscillatorNodeMock;
export const StereoPannerNode = StereoPannerNodeMock;
export const PannerNode = PannerNodeMock;
export const WaveShaperNode = WaveShaperNodeMock;
export const IIRFilterNode = IIRFilterNodeMock;
export const PeriodicWave = PeriodicWaveMock;

export const AudioManager = new AudioManagerMock();
export const PlaybackNotificationManager =
  new PlaybackNotificationManagerMock();
export const RecordingNotificationManager =
  new RecordingNotificationManagerMock();

export { FilePreset };

export const NotSupportedError = NotSupportedErrorMock;
export const InvalidAccessError = InvalidAccessErrorMock;
export const InvalidStateError = InvalidStateErrorMock;
export const IndexSizeError = IndexSizeErrorMock;
export const RangeError = globalThis.RangeError;
export const AudioApiError = AudioApiErrorMock;

// Export functions
export {
  concatAudioFiles,
  decodeAudioData,
  decodePCMInBase64,
  encodeAudioData,
  getAudioDuration,
  openAudioDecodeStream,
  setMockSystemVolume,
  useSystemVolume,
  useAudioInput,
  useAudioTagContext,
  isPlaybackActive,
  Audio,
  AudioControls,
  LoadCustomWasm,
  AutomationEventType,
  BitDepth,
  FlacCompressionLevel,
  IOSAudioQuality,
};

// Type exports to allow using classes as types
export type AnalyserNode = AnalyserNodeMock;
export type AudioBuffer = AudioBufferMock;
export type AudioConsumer = AudioConsumerMock;
export type AudioDecodeStream = AudioDecodeStreamMock;
export type AudioBufferQueueSourceNode = AudioBufferQueueSourceNodeMock;
export type AudioBufferSourceNode = AudioBufferSourceNodeMock;
export type AudioContext = AudioContextMock;
export type AudioDestinationNode = AudioDestinationNodeMock;
export type AudioListener = AudioListenerMock;
export type AudioNode = AudioNodeMock;
export type AudioParam = AudioParamMock;
export type AudioRecorder = AudioRecorderMock;
export type AudioScheduledSourceNode = AudioScheduledSourceNodeMock;
export type BaseAudioContext = BaseAudioContextMock;
export type BiquadFilterNode = BiquadFilterNodeMock;
export type ChannelMergerNode = ChannelMergerNodeMock;
export type ChannelSplitterNode = ChannelSplitterNodeMock;
export type ConstantSourceNode = ConstantSourceNodeMock;
export type ConvolverNode = ConvolverNodeMock;
export type DelayNode = DelayNodeMock;
export type GainNode = GainNodeMock;
export type MediaElementAudioSourceNode = MediaElementAudioSourceNodeMock;
export type OfflineAudioContext = OfflineAudioContextMock;
export type OscillatorNode = OscillatorNodeMock;
export type StereoPannerNode = StereoPannerNodeMock;
export type PannerNode = PannerNodeMock;
export type WaveShaperNode = WaveShaperNodeMock;
export type IIRFilterNode = IIRFilterNodeMock;
export type PeriodicWave = PeriodicWaveMock;

// Export types and enums
export {
  AudioContextOptions,
  AudioRecorderCallbackOptions,
  AudioRecorderFileOptions,
  BiquadFilterType,
  ChannelCountMode,
  ChannelInterpretation,
  ContextState,
  FileDirectory,
  FileFormat,
  FileInfo,
  FilePresetType,
  OfflineAudioContextOptions,
  OscillatorType,
  OverSampleType,
  Result,
  AnalyserOptions,
  AudioBufferSourceOptions,
  AudioBufferQueueSourceOptions,
  BiquadFilterOptions,
  ConstantSourceOptions,
  ConvolverOptions,
  DelayOptions,
  GainOptions,
  OscillatorOptions,
  PeriodicWaveOptions,
  StereoPannerOptions,
  PannerOptions,
  PanningModelType,
  DistanceModelType,
  WaveShaperOptions,
};

export default {
  AnalyserNode: AnalyserNodeMock,
  AudioBuffer: AudioBufferMock,
  AudioDecodeStream: AudioDecodeStreamMock,
  AudioBufferQueueSourceNode: AudioBufferQueueSourceNodeMock,
  AudioBufferSourceNode: AudioBufferSourceNodeMock,
  AudioContext: AudioContextMock,
  AudioDestinationNode: AudioDestinationNodeMock,
  AudioListener: AudioListenerMock,
  AudioNode: AudioNodeMock,
  AudioParam: AudioParamMock,
  AudioRecorder: AudioRecorderMock,
  AudioConsumer: AudioConsumerMock,
  AudioScheduledSourceNode: AudioScheduledSourceNodeMock,
  BaseAudioContext: BaseAudioContextMock,
  BiquadFilterNode: BiquadFilterNodeMock,
  ChannelMergerNode: ChannelMergerNodeMock,
  ChannelSplitterNode: ChannelSplitterNodeMock,
  ConstantSourceNode: ConstantSourceNodeMock,
  ConvolverNode: ConvolverNodeMock,
  DelayNode: DelayNodeMock,
  GainNode: GainNodeMock,
  MediaElementAudioSourceNode: MediaElementAudioSourceNodeMock,
  OfflineAudioContext: OfflineAudioContextMock,
  OscillatorNode: OscillatorNodeMock,
  StereoPannerNode: StereoPannerNodeMock,
  PannerNode: PannerNodeMock,
  WaveShaperNode: WaveShaperNodeMock,
  IIRFilterNode: IIRFilterNodeMock,
  PeriodicWave: PeriodicWaveMock,

  // Functions
  decodeAudioData,
  decodePCMInBase64,
  getAudioDuration,
  openAudioDecodeStream,
  changePlaybackSpeed,
  concatAudioFiles,
  encodeAudioData,
  useSystemVolume,
  setMockSystemVolume,
  useAudioInput,
  useAudioTagContext,
  isPlaybackActive,
  LoadCustomWasm,

  // Components
  Audio,
  AudioControls,

  // System
  AudioManager,
  PlaybackNotificationManager,
  RecordingNotificationManager,

  // Utils
  FilePreset,

  // Errors
  NotSupportedError: NotSupportedErrorMock,
  InvalidAccessError: InvalidAccessErrorMock,
  InvalidStateError: InvalidStateErrorMock,
  IndexSizeError: IndexSizeErrorMock,
  RangeError: globalThis.RangeError,
  AudioApiError: AudioApiErrorMock,

  // Enums
  AutomationEventType,
  BitDepth,
  FileDirectory,
  FileFormat,
  FlacCompressionLevel,
  IOSAudioQuality,
};
