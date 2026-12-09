import { AudioEventCallback, AudioEventName } from './events/types';
import type {
  AnalyserOptions,
  AudioTimestamp,
  AudioBufferSourceOptions,
  AudioRecorderCallbackOptions,
  AudioRecorderFileOptions,
  AutomationEventData,
  AudioBufferQueueSourceOptions,
  BiquadFilterOptions,
  BiquadFilterType,
  ChannelCountMode,
  ChannelInterpretation,
  ChannelMergerOptions,
  ChannelSplitterOptions,
  ConstantSourceOptions,
  ConvolverOptions,
  DelayOptions,
  FileInfo,
  GainOptions,
  IIRFilterOptions,
  OscillatorOptions,
  OscillatorType,
  RecordingClock,
  OverSampleType,
  Result,
  StereoPannerOptions,
  PannerOptions,
  PanningModelType,
  DistanceModelType,
  WaveShaperOptions,
  AudioFileSourceOptions,
  AudioEncoderOptions,
  EncodedFileInfo,
} from './types';
import type {
  AndroidSystemOptions,
  AudioDeviceInfo,
  AudioDevicesInfo,
  AudioFocusType,
  CommunicationDevice,
  IOSSystemOptions,
} from './system/types';

// IMPORTANT: use only IClass, because it is a part of contract between cpp host object and js layer

export interface IOscillatorOptions extends Omit<
  OscillatorOptions,
  'periodicWave'
> {
  periodicWave?: IPeriodicWave;
}

export interface IBaseAudioContext {
  readonly destination: IAudioDestinationNode;
  readonly listener: IAudioListener;
  readonly sampleRate: number;
  readonly currentTime: number;

  readonly state: string;
  // passing subscriptionId(uint_64 in cpp, string in js) to the cpp
  onstatechange: string;

  createRecorderAdapter(): IRecorderAdapterNode;
  createOscillator(oscillatorOptions: IOscillatorOptions): IOscillatorNode;
  createConstantSource(
    constantSourceOptions: ConstantSourceOptions
  ): IConstantSourceNode;
  createGain(gainOptions: GainOptions): IGainNode;
  createStereoPanner(
    stereoPannerOptions: StereoPannerOptions
  ): IStereoPannerNode;
  createPanner(pannerOptions: PannerOptions): IPannerNode;
  createBiquadFilter: (
    biquadFilterOptions: BiquadFilterOptions
  ) => IBiquadFilterNode;
  createBufferSource: (
    audioBufferSourceOptions: AudioBufferSourceOptions
  ) => IAudioBufferSourceNode;
  createDelay(delayOptions: DelayOptions): IDelayNode;
  createIIRFilter: (IIRFilterOptions: IIRFilterOptions) => IIIRFilterNode;
  createBufferQueueSource: (
    audioBufferQueueSourceOptions: AudioBufferQueueSourceOptions
  ) => IAudioBufferQueueSourceNode;
  createPeriodicWave: (
    real: Float32Array,
    imag: Float32Array,
    disableNormalization: boolean
  ) => IPeriodicWave;
  createAnalyser: (analyserOptions: AnalyserOptions) => IAnalyserNode;
  createConvolver: (convolverOptions: ConvolverOptions) => IConvolverNode;
  createWaveShaper: (waveShaperOptions: WaveShaperOptions) => IWaveShaperNode;
  createChannelMerger: (
    channelMergerOptions: ChannelMergerOptions
  ) => IChannelMergerNode;
  createChannelSplitter: (
    channelSplitterOptions: ChannelSplitterOptions
  ) => IChannelSplitterNode;
  createFileSource: (
    audioFileOptions: AudioFileSourceOptions
  ) => IAudioFileSourceNode | null; // null when FFmpeg is not enabled, but needed
}

export interface IAudioContext extends IBaseAudioContext {
  readonly baseLatency: number;
  readonly outputLatency: number;
  getOutputTimestamp(): AudioTimestamp;
  createMediaElementSource: () => IMediaElementAudioSourceNode;
  close(): Promise<undefined>;
  resume(): Promise<undefined>;
  suspend(): Promise<undefined>;
  onerror: string;
}

export interface IOfflineAudioContext extends IBaseAudioContext {
  resume(): Promise<undefined>;
  suspend(suspendTime: number): Promise<undefined>;
  startRendering(): Promise<IAudioBuffer>;
}

export interface IAudioNode {
  readonly numberOfInputs: number;
  readonly numberOfOutputs: number;
  channelCount: number;
  channelCountMode: ChannelCountMode;
  channelInterpretation: ChannelInterpretation;

  connect(
    destination: IAudioNode | IAudioParam,
    output?: number,
    input?: number
  ): void;
  disconnect(
    destinationOrOutput?: IAudioNode | IAudioParam | number,
    output?: number,
    input?: number
  ): void;
}

export interface IDelayNode extends IAudioNode {
  readonly delayTime: IAudioParam;
}

export interface IGainNode extends IAudioNode {
  readonly gain: IAudioParam;
}

export interface IChannelMergerNode extends IAudioNode {}

export interface IChannelSplitterNode extends IAudioNode {}

export interface IStereoPannerNode extends IAudioNode {
  readonly pan: IAudioParam;
}

export interface IPannerNode extends IAudioNode {
  readonly positionX: IAudioParam;
  readonly positionY: IAudioParam;
  readonly positionZ: IAudioParam;
  readonly orientationX: IAudioParam;
  readonly orientationY: IAudioParam;
  readonly orientationZ: IAudioParam;
  panningModel: PanningModelType;
  distanceModel: DistanceModelType;
  refDistance: number;
  maxDistance: number;
  rolloffFactor: number;
  coneInnerAngle: number;
  coneOuterAngle: number;
  coneOuterGain: number;
}

export interface IBiquadFilterNode extends IAudioNode {
  readonly frequency: IAudioParam;
  readonly detune: IAudioParam;
  readonly Q: IAudioParam;
  readonly gain: IAudioParam;
  type: BiquadFilterType;

  getFrequencyResponse(
    frequencyArray: Float32Array,
    magResponseOutput: Float32Array,
    phaseResponseOutput: Float32Array
  ): void;
}

export interface IIIRFilterNode extends IAudioNode {
  getFrequencyResponse(
    frequencyArray: Float32Array,
    magResponseOutput: Float32Array,
    phaseResponseOutput: Float32Array
  ): void;
}

export interface IAudioDestinationNode extends IAudioNode {}

export interface IAudioListener {
  readonly positionX: IAudioParam;
  readonly positionY: IAudioParam;
  readonly positionZ: IAudioParam;
  readonly forwardX: IAudioParam;
  readonly forwardY: IAudioParam;
  readonly forwardZ: IAudioParam;
  readonly upX: IAudioParam;
  readonly upY: IAudioParam;
  readonly upZ: IAudioParam;
}

export interface IAudioScheduledSourceNode extends IAudioNode {
  start(when: number): void;
  stop: (when: number) => void;
  /** Set on the audio thread when the node finishes; never cleared. */
  readonly hasEnded: boolean;

  // passing subscriptionId(uint_64 in cpp, string in js) to the cpp
  onended: string;
}

export interface IAudioBufferBaseSourceNode extends IAudioScheduledSourceNode {
  detune: IAudioParam;
  playbackRate: IAudioParam;

  getInputLatency: () => number;
  getOutputLatency: () => number;

  // passing subscriptionId(uint_64 in cpp, string in js) to the cpp
  onpositionchanged: string;
  // set how often the onpositionchanged event is called
  onpositionchangedInterval: number;
}

export interface IOscillatorNode extends IAudioScheduledSourceNode {
  readonly frequency: IAudioParam;
  readonly detune: IAudioParam;
  type: OscillatorType;

  setPeriodicWave(periodicWave: IPeriodicWave): void;
}

export interface IConstantSourceNode extends IAudioScheduledSourceNode {
  readonly offset: IAudioParam;
}

export interface IAudioBufferSourceNode extends IAudioBufferBaseSourceNode {
  loop: boolean;
  loopSkip: boolean;
  loopStart: number;
  loopEnd: number;

  start: (when?: number, offset?: number, duration?: number) => void;
  setBuffer: (audioBuffer: IAudioBuffer | null) => void;

  // passing subscriptionId(uint_64 in cpp, string in js) to the cpp
  onloopended: string;
}

export interface IAudioBufferQueueSourceNode extends IAudioBufferBaseSourceNode {
  dequeueBuffer: (bufferId: number) => void;
  clearBuffers: () => void;

  // returns bufferId
  enqueueBuffer: (audioBuffer: IAudioBuffer) => string;
  start: (when?: number, offset?: number) => void;
  pause: () => void;
  resume: (when?: number) => void;

  // passing subscriptionId(uint_64 in cpp, string in js) to the cpp
  onbufferended: string;
}

export interface IAudioFileSourceNode extends IAudioScheduledSourceNode {
  volume?: number;
  playbackRate: number;
  preservesPitch: boolean;
  loop: boolean;
  readonly currentTime: number;
  readonly duration: number;
  pause: () => void;
  seekToTime: (seconds: number) => void;

  // passing subscriptionId(uint_64 in cpp, string in js) to the cpp
  onpositionchanged: string;
  onbufferingstatechanged: string;
}

export interface IMediaElementAudioSourceNode extends IAudioNode {}

export interface IConvolverNode extends IAudioNode {
  normalize: boolean;

  setBuffer: (audioBuffer: IAudioBuffer | null) => void;
}

export interface IAudioBuffer {
  readonly length: number;
  readonly duration: number;
  readonly sampleRate: number;
  readonly numberOfChannels: number;

  getChannelData(channel: number): Float32Array<ArrayBuffer>;
  copyFromChannel(
    destination: Float32Array<ArrayBuffer>,
    channelNumber: number,
    startInChannel: number
  ): void;
  copyToChannel(
    source: Float32Array<ArrayBuffer>,
    channelNumber: number,
    startInChannel: number
  ): void;
}

export interface IAudioParam {
  value: number;
  defaultValue: number;
  minValue: number;
  maxValue: number;

  setValueAtTime: (value: number, startTime: number) => void;
  linearRampToValueAtTime: (value: number, endTime: number) => void;
  exponentialRampToValueAtTime: (value: number, endTime: number) => void;
  setTargetAtTime: (
    target: number,
    startTime: number,
    timeConstant: number
  ) => void;
  setValueCurveAtTime: (
    values: Float32Array,
    startTime: number,
    duration: number
  ) => void;
  cancelScheduledValues: (cancelTime: number) => void;
  cancelAndHoldAtTime: (cancelTime: number) => void;
  checkCurveExclusion: (eventData: AutomationEventData) => Result<void>;
}

export interface IPeriodicWave {}

export interface IAnalyserNode extends IAudioNode {
  fftSize: number;
  minDecibels: number;
  maxDecibels: number;
  smoothingTimeConstant: number;

  getFloatFrequencyData: (array: Float32Array) => void;
  getByteFrequencyData: (array: Uint8Array) => void;
  getFloatTimeDomainData: (array: Float32Array) => void;
  getByteTimeDomainData: (array: Uint8Array) => void;
}

export interface IRecorderAdapterNode extends IAudioNode {
  /** The node's end the recorder feeds; add it with `addConsumer`. */
  readonly consumer: IAudioConsumer;
}

export interface IWaveShaperNode extends IAudioNode {
  oversample: OverSampleType;

  setCurve(curve: Float32Array | null): void;
}
/** A native `AudioConsumerHostObject`; opaque to JS. */
export interface IAudioConsumer {}

export interface IAudioRecorderCallbackOptions extends AudioRecorderCallbackOptions {
  callbackId: string;
}

export interface IAudioRecorder {
  // default recorder methods
  start: () => Promise<void>;
  stop: () => Promise<FileInfo>;
  isRecording: () => boolean;
  isPaused: () => boolean;

  enableFileOutput: (options: AudioRecorderFileOptions) => Result<{}>;
  disableFileOutput: () => Promise<void>;

  // pause and resume methods for file recording
  pause: () => Promise<void>;
  resume: () => Promise<void>;

  addConsumer: (consumer: IAudioConsumer) => Result<void>;
  removeConsumer: (consumer: IAudioConsumer) => void;

  setOnError: (options: { callbackId: string }) => void;
  clearOnError: () => void;

  readonly inputLatency: number;
  readonly clock: RecordingClock;
}

export interface IAudioDecoder {
  decodeWithMemoryBlock: (
    arrayBuffer: ArrayBuffer,
    sampleRate?: number
  ) => Promise<IAudioBuffer>;
  decodeWithFilePath: (
    sourcePath: string,
    sampleRate?: number
  ) => Promise<IAudioBuffer>;
  decodeWithPCMInBase64: (
    b64: string,
    inputSampleRate: number,
    inputChannelCount: number,
    interleaved?: boolean
  ) => Promise<IAudioBuffer>;
  openStreamWithMemoryBlock: (
    arrayBuffer: ArrayBuffer,
    sampleRate: number
  ) => Promise<IAudioDecodeStream>;
  openStreamWithFilePath: (
    sourcePath: string,
    sampleRate: number
  ) => Promise<IAudioDecodeStream>;
}

export interface IAudioDecodeStream {
  readonly sampleRate: number;
  readonly numberOfChannels: number;
  readonly duration: number;

  /** Resolves with `null` once the source has ended. */
  read: (frameCount: number) => Promise<IAudioBuffer | null>;
  seek: (seconds: number) => Promise<void>;
  close: () => void;
}

export interface IAudioEncoder {
  encode: (
    buffers: IAudioBuffer[],
    options: Required<AudioEncoderOptions>
  ) => Promise<EncodedFileInfo>;
}

export interface IAudioFileUtils {
  concatAudioFiles: (
    inputPaths: string[],
    outputPath: string
  ) => Promise<string>;
  probeDuration: (
    input: ArrayBuffer | string,
    sampleRate?: number,
    headers?: Record<string, string>
  ) => Promise<number | null>;
}

export interface IAudioEventEmitter {
  addAudioEventListener<Name extends AudioEventName>(
    name: Name,
    callback: AudioEventCallback<Name>
  ): string;
  removeAudioEventListener<Name extends AudioEventName>(
    name: Name,
    subscriptionId: string
  ): void;
}

/**
 * `__AudioManager`: the platform's session, devices and notifications.
 * Permissions are on the TurboModule.
 */
export interface IAudioManager {
  getDevicePreferredSampleRate(): number;
  getSystemVolume(): number;

  setAudioSessionActivity(enabled: boolean): Promise<void>;
  setSystemOptions(ios: IOSSystemOptions, android: AndroidSystemOptions): void;
  disableSessionManagement(): void;

  observeAudioInterruptions(focusType: AudioFocusType, enabled: boolean): void;
  activelyReclaimSession(enabled: boolean): void;
  observeVolumeChanges(enabled: boolean): void;

  getDevicesInfo(): Promise<AudioDevicesInfo>;
  /** `null` drops the selection, so the system chooses the input again. */
  setInputDevice(deviceId: string | null): Promise<void>;
  setCommunicationDevice(device: CommunicationDevice): Promise<void>;
  getCommunicationDevice(): Promise<AudioDeviceInfo | null>;

  showNotification(
    type: 'playback' | 'recording' | 'simple',
    key: string,
    options: Record<
      string,
      string | number | boolean | { uri: string } | undefined
    >
  ): Promise<void>;
  hideNotification(key: string): Promise<void>;
  isNotificationActive(key: string): Promise<boolean>;
}
