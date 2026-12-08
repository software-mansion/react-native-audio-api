import type PeriodicWave from './core/PeriodicWave';

export interface AudioBufferLike {
  readonly length: number;
  readonly duration: number;
  readonly sampleRate: number;
  readonly numberOfChannels: number;
  getChannelData(channel: number): Float32Array<ArrayBuffer>;
  copyFromChannel(
    dest: Float32Array<ArrayBuffer>,
    channelNumber: number,
    startInChannel?: number
  ): void;
  copyToChannel(
    source: Float32Array<ArrayBuffer>,
    channelNumber: number,
    startInChannel?: number
  ): void;
}

export type Result<T> =
  | ({ status: 'success' } & T)
  | { status: 'error'; message: string };

export type ChannelCountMode = 'max' | 'clamped-max' | 'explicit';

export type ChannelInterpretation = 'speakers' | 'discrete';

export type BiquadFilterType =
  | 'lowpass'
  | 'highpass'
  | 'bandpass'
  | 'lowshelf'
  | 'highshelf'
  | 'peaking'
  | 'notch'
  | 'allpass';

export type ContextState = 'running' | 'closed' | 'suspended';

export type OscillatorType =
  | 'sine'
  | 'square'
  | 'sawtooth'
  | 'triangle'
  | 'custom';

export type AudioContextLatencyCategory =
  | 'balanced'
  | 'interactive'
  | 'playback';

export interface AudioContextOptions {
  sampleRate?: number;
  /**
   * What the context should optimize its output stream for; defaults to
   * `'interactive'`. See the platform table in the docs. Numeric hints are not
   * supported yet.
   */
  latencyHint?: AudioContextLatencyCategory;
  androidOutputProfile?: AndroidOutputProfile;
}

export type AndroidOutputProfile = 'media' | 'game' | 'voiceCommunication';

/**
 * One moment on two clocks: the context's `currentTime` axis and the
 * `performance.now()` axis. Returned by `AudioContext.getOutputTimestamp()`.
 */
export interface AudioTimestamp {
  /** Seconds, on the context's `currentTime` axis. */
  contextTime: number;
  /** Milliseconds, on the `performance.now()` axis. */
  performanceTime: number;
}

export interface OfflineAudioContextOptions {
  numberOfChannels: number;
  length: number;
  sampleRate: number;
}

export enum FileDirectory {
  Document = 0,
  Cache = 1,
}

// Values must stay in sync with the C++ `AudioFileProperties::Format` enum.
// Support is platform-dependent; unsupported formats fail when recording starts.
// See the audio recorder docs for the per-platform format matrix.
export enum FileFormat {
  Wav,
  Caf,
  M4A,
  Adts,
  Flac,
  Aiff,
  Alac,
  OpusOgg,
  OpusWebm,
  VorbisWebm,
  Ulaw,
  Alaw,
}

export enum IOSAudioQuality {
  Min = 0,
  Low = 1,
  Medium = 2,
  High = 3,
  Max = 4,
}

export enum BitDepth {
  Bit16 = 0,
  Bit24 = 1,
  Bit32 = 2,
}

export enum FlacCompressionLevel {
  L0 = 0,
  L1 = 1,
  L2 = 2,
  L3 = 3,
  L4 = 4,
  L5 = 5,
  L6 = 6,
  L7 = 7,
  L8 = 8,
}

export interface FilePresetType {
  bitRate: number;
  sampleRate: number;
  bitDepth: BitDepth;
  iosQuality: IOSAudioQuality;
  flacCompressionLevel: FlacCompressionLevel;
}

export type AndroidInputPreset =
  | 'generic'
  | 'camcorder'
  | 'voiceRecognition'
  | 'voiceCommunication'
  | 'unprocessed'
  | 'voicePerformance';

/** Configures the platform capture chain when the recorder is created. */
export interface AudioRecorderOptions {
  /**
   * Preprocessing chain applied to the capture stream (Android only), mapped to
   * Oboe's
   * [`InputPreset`](https://github.com/google/oboe/blob/0da326e4ef878eac0c032e11ea84ca0a6811aafd/include/oboe/Definitions.h#L470).
   * The platform default, `voiceRecognition`, applies no acoustic echo
   * cancellation - use `voiceCommunication` to engage the platform AEC/NS
   * chain.
   */
  androidInputPreset?: AndroidInputPreset;

  /**
   * Runs the capture chain through Apple's voice-processing I/O (iOS only):
   * acoustic echo cancellation, noise suppression and automatic gain control.
   * Defaults to `false`, which keeps the raw microphone signal.
   */
  iosVoiceProcessing?: boolean;
}

/** Configures one recording session, passed to `AudioRecorder.start`. */
export interface AudioRecorderStartOptions {
  /**
   * Seconds of audio after which the recording stops. The native recorder
   * counts the recorded frames, so the limit holds in the background, where JS
   * timers do not run, and the file ends at exactly this duration. Paused time
   * does not count. Must be positive. The recording notification is not hidden;
   * hide it from `AudioRecorder.onMaxDurationReached`.
   */
  maxDuration?: number;
}

export interface AudioRecorderFileOptions {
  channelCount?: number;
  rotateIntervalBytes?: number;

  format?: FileFormat;
  preset?: FilePresetType;

  directory?: FileDirectory;
  subDirectory?: string;

  /**
   * Names the output file outright — no timestamp is added, so supply whatever
   * identity you need (a session id, your own timestamp). Left unset, the
   * library generates `recording_<timestamp>` instead.
   *
   * Give a bare name: no extension (it follows from `format`), no path
   * separators and no `..`. With `rotateIntervalBytes` set, `_001`, `_002`, …
   * are appended, because one recording then spans several files.
   *
   * An existing file of the same name is overwritten, with a warning in the
   * native log, so make the name unique per recording yourself.
   */
  fileName?: string;

  androidFlushIntervalMs?: number;
}

export interface FileInfo {
  paths: string[];
  /** The size of the recorded file (in MB). */
  size: number;
  /** The duration of the recording (in seconds). */
  duration: number;
}

/**
 * A recorder's duration, readable from a worklet: capture it in a UI worklet
 * (for example Reanimated's `useFrameCallback`) and read `currentDuration` on
 * the UI thread, without going through the JS thread.
 */
export interface RecordingClock {
  /** What `AudioRecorder.getCurrentDuration()` returns (in seconds). */
  readonly currentDuration: number;
}

export type ProcessorMode = 'processInPlace' | 'processThrough';

export interface AudioNodeOptions {
  channelCount?: number;
  channelCountMode?: ChannelCountMode;
  channelInterpretation?: ChannelInterpretation;
}

export interface GainOptions extends AudioNodeOptions {
  gain?: number;
}

export interface ChannelMergerOptions extends AudioNodeOptions {
  numberOfInputs?: number;
}

export interface ChannelSplitterOptions extends AudioNodeOptions {
  numberOfOutputs?: number;
}

export interface StereoPannerOptions extends AudioNodeOptions {
  pan?: number;
}

export type PanningModelType = 'equalpower';

export type DistanceModelType = 'linear' | 'inverse' | 'exponential';

export interface PannerOptions extends AudioNodeOptions {
  panningModel?: PanningModelType;
  distanceModel?: DistanceModelType;
  positionX?: number;
  positionY?: number;
  positionZ?: number;
  orientationX?: number;
  orientationY?: number;
  orientationZ?: number;
  refDistance?: number;
  maxDistance?: number;
  rolloffFactor?: number;
  coneInnerAngle?: number;
  coneOuterAngle?: number;
  coneOuterGain?: number;
}

export interface AnalyserOptions extends AudioNodeOptions {
  fftSize?: number;
  minDecibels?: number;
  maxDecibels?: number;
  smoothingTimeConstant?: number;
}

export interface OptionsValidator<T> {
  validate(options?: T): void;
}

export interface BiquadFilterOptions extends AudioNodeOptions {
  type?: BiquadFilterType;
  frequency?: number;
  detune?: number;
  Q?: number;
  gain?: number;
}

export interface OscillatorOptions extends AudioNodeOptions {
  type?: OscillatorType;
  frequency?: number;
  detune?: number;
  periodicWave?: PeriodicWave;
}

interface BaseAudioBufferSourceOptions extends AudioNodeOptions {
  detune?: number;
  playbackRate?: number;
  pitchCorrection?: boolean;
}

export type AudioBufferQueueSourceOptions = BaseAudioBufferSourceOptions;

export interface AudioBufferSourceOptions extends BaseAudioBufferSourceOptions {
  buffer?: AudioBufferLike;
  loop?: boolean;
  loopStart?: number;
  loopEnd?: number;
}

export interface ConvolverOptions extends AudioNodeOptions {
  buffer?: AudioBufferLike;
  disableNormalization?: boolean;
}

export interface AudioFileSourceOptions extends AudioNodeOptions {
  source: ArrayBuffer | string;
  headers?: Record<string, string>;
  loop?: boolean;
  volume?: number;
  playbackRate?: number;
  preservesPitch?: boolean;
}

export interface ConstantSourceOptions extends AudioNodeOptions {
  offset?: number;
}

export interface PeriodicWaveConstraints {
  disableNormalization?: boolean;
}

export interface PeriodicWaveOptions extends PeriodicWaveConstraints {
  real?: number[] | Float32Array;
  imag?: number[] | Float32Array;
}

export interface AudioBufferOptions {
  length: number;
  numberOfChannels?: number;
  sampleRate: number;
}

export interface IIRFilterOptions extends AudioNodeOptions {
  feedforward: number[];
  feedback: number[];
}
export type OverSampleType = 'none' | '2x' | '4x';

export interface AudioRecorderCallbackOptions {
  /**
   * The desired sample rate (in Hz) for audio buffers delivered to the
   * recording callback. Common values include 44100 or 48000 Hz. The actual
   * sample rate may differ depending on hardware and system capabilities.
   */
  sampleRate: number;

  /**
   * The preferred size of each audio buffer, expressed as the number of samples
   * per channel. Smaller buffers reduce latency but increase CPU load, while
   * larger buffers improve efficiency at the cost of higher latency.
   */
  bufferLength: number;

  /**
   * The desired number of audio channels per buffer. Typically 1 for mono or 2
   * for stereo recordings.
   */
  channelCount: number;
}

export interface DelayOptions extends AudioNodeOptions {
  maxDelayTime?: number;
  delayTime?: number;
}

export interface WaveShaperOptions extends AudioNodeOptions {
  curve?: number[] | Float32Array;
  oversample?: OverSampleType;
}

export type DecodeDataInput = number | string | ArrayBuffer;

export interface AudioDecodeStreamOptions {
  /**
   * Sample rate of the decoded audio, in Hz. Defaults to the sample rate of the
   * source; on web, where the browser resamples what it decodes, to 44100.
   */
  sampleRate?: number;
  /** Options of the request that downloads a remote source. */
  fetchOptions?: RequestInit;
}
export type AudioDurationInput = string | ArrayBuffer;

export enum AutomationEventType {
  LINEAR_RAMP,
  EXPONENTIAL_RAMP,
  SET_VALUE,
  SET_TARGET,
  SET_VALUE_CURVE,
}

export type AutomationEventData =
  | { type: AutomationEventType.SET_VALUE; automationTime: number }
  | { type: AutomationEventType.LINEAR_RAMP; automationTime: number }
  | {
      type: AutomationEventType.EXPONENTIAL_RAMP;
      automationTime: number;
    }
  | {
      type: AutomationEventType.SET_TARGET;
      automationTime: number;
    }
  | {
      type: AutomationEventType.SET_VALUE_CURVE;
      automationTime: number;
      duration: number;
    };
