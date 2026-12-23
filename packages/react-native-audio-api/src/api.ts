import './registerModule';

export { default as AnalyserNode } from './core/analysis/AnalyserNode';
export { default as AudioBuffer } from './audiodata/AudioBuffer';
export { default as AudioConsumer } from './core/inputs/AudioConsumer';
export { default as AudioBufferQueueSourceNode } from './core/sources/AudioBufferQueueSourceNode';
export { default as AudioBufferSourceNode } from './core/sources/AudioBufferSourceNode';
export { default as AudioContext } from './core/AudioContext';
export {
  decodeAudioData,
  decodePCMInBase64,
  openAudioDecodeStream,
} from './decoding/AudioDecoder';
export { default as AudioDecodeStream } from './decoding/AudioDecodeStream';
export { encodeAudioData } from './encoding/AudioEncoder';
export { concatAudioFiles, getAudioDuration } from './encoding/AudioFileUtils';
export { default as AudioDestinationNode } from './core/destinations/AudioDestinationNode';
export { default as AudioListener } from './core/AudioListener';
export { default as AudioNode } from './core/AudioNode';
export { default as AudioParam } from './core/param/AudioParam';
export { default as AudioRecorder } from './core/inputs/AudioRecorder';
export { default as AudioScheduledSourceNode } from './core/sources/AudioScheduledSourceNode';
export { default as BaseAudioContext } from './core/BaseAudioContext';
export { default as BiquadFilterNode } from './core/effects/BiquadFilterNode';
export { default as ChannelMergerNode } from './core/effects/channel_merger/ChannelMergerNode';
export { default as ChannelSplitterNode } from './core/effects/channel_splitter/ChannelSplitterNode';
export { default as ConstantSourceNode } from './core/sources/ConstantSourceNode';
export { default as ConvolverNode } from './core/effects/ConvolverNode';
export { default as DelayNode } from './core/effects/DelayNode';
export { default as GainNode } from './core/effects/GainNode';
export { default as IIRFilterNode } from './core/effects/IIRFilterNode';
export { default as MediaElementAudioSourceNode } from './core/sources/MediaElementAudioSourceNode';
export { default as OfflineAudioContext } from './core/OfflineAudioContext';
export { default as OscillatorNode } from './core/sources/OscillatorNode';
export { default as PeriodicWave } from './core/effects/PeriodicWave';
export { default as StereoPannerNode } from './core/effects/StereoPannerNode';
export { default as PannerNode } from './core/effects/PannerNode';
export { default as WaveShaperNode } from './core/effects/WaveShaperNode';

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
export type { MediaElementAudioSourceOptions } from './core/sources/MediaElementAudioSourceNode';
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
