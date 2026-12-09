import './AudioAPIModule';

export { default as AnalyserNode } from './core/AnalyserNode';
export { default as AudioBuffer } from './core/AudioBuffer';
export { default as AudioConsumer } from './core/inputs/AudioConsumer';
export { default as AudioBufferQueueSourceNode } from './core/AudioBufferQueueSourceNode';
export { default as AudioBufferSourceNode } from './core/AudioBufferSourceNode';
export { default as AudioContext } from './core/AudioContext';
export {
  decodeAudioData,
  decodePCMInBase64,
  openAudioDecodeStream,
} from './core/AudioDecoder';
export { default as AudioDecodeStream } from './core/AudioDecodeStream';
export { encodeAudioData } from './core/AudioEncoder';
export { concatAudioFiles, getAudioDuration } from './core/AudioFileUtils';
export { default as AudioDestinationNode } from './core/AudioDestinationNode';
export { default as AudioListener } from './core/AudioListener';
export { default as AudioNode } from './core/AudioNode';
export { default as AudioParam } from './core/AudioParam';
export { default as AudioRecorder } from './core/inputs/AudioRecorder';
export { default as AudioScheduledSourceNode } from './core/AudioScheduledSourceNode';
export { default as BaseAudioContext } from './core/BaseAudioContext';
export { default as BiquadFilterNode } from './core/BiquadFilterNode';
export { default as ChannelMergerNode } from './core/ChannelMergerNode';
export { default as ChannelSplitterNode } from './core/ChannelSplitterNode';
export { default as ConstantSourceNode } from './core/ConstantSourceNode';
export { default as ConvolverNode } from './core/ConvolverNode';
export { default as DelayNode } from './core/DelayNode';
export { default as GainNode } from './core/GainNode';
export { default as IIRFilterNode } from './core/IIRFilterNode';
export { default as MediaElementAudioSourceNode } from './core/MediaElementAudioSourceNode';
export { default as OfflineAudioContext } from './core/OfflineAudioContext';
export { default as OscillatorNode } from './core/OscillatorNode';
export { default as PeriodicWave } from './core/PeriodicWave';
export { default as StereoPannerNode } from './core/StereoPannerNode';
export { default as PannerNode } from './core/PannerNode';
export { default as WaveShaperNode } from './core/WaveShaperNode';

export {
  AudioApiError,
  IndexSizeError,
  InvalidAccessError,
  InvalidStateError,
  RangeError,
  NotSupportedError,
} from './errors';
export * from './system/types';
export * from './types';

// React components (Audio tag)
export * from './Audio';
export { default as Audio } from './Audio';
export { default as AudioControls } from './Audio/controls/AudioControls';
export type { MediaElementAudioSourceOptions } from './core/MediaElementAudioSourceNode';
export type { default as AudioEventSubscription } from './events/AudioEventSubscription';
export { default as FilePreset } from './utils/filePresets';

// Notification System
export {
  PlaybackNotificationManager,
  RecordingNotificationManager,
} from './system/notification';

export { default as AudioManager } from './system';

export {
  NotificationManager,
  PlaybackControlName,
  PlaybackNotificationEventName,
  PlaybackNotificationInfo,
} from './system/notification';

// Web loads its pitch-correction worklet at runtime; native pitch correction runs in the
// C++ engine, so there is nothing to load.
export async function LoadCustomWasm(_pathPrefix?: string): Promise<void> {}
