import './registerModule';
import { notSupportedOnWeb } from './web-core/NotSupportedOnWeb.web';

export { default as AudioBuffer } from './web-core/audiodata/AudioBuffer.web';
export { default as AudioBufferSourceNode } from './web-core/sources/AudioBufferSourceNode.web';
export { default as AudioContext } from './web-core/AudioContext.web';
export { default as OfflineAudioContext } from './web-core/OfflineAudioContext.web';
export { default as AudioDestinationNode } from './web-core/destinations/AudioDestinationNode.web';
export { default as AudioListener } from './web-core/AudioListener.web';
export { default as AudioNode } from './web-core/AudioNode.web';
export { default as AnalyserNode } from './web-core/analysis/AnalyserNode.web';
export { default as AudioParam } from './web-core/param/AudioParam.web';
export { default as AudioScheduledSourceNode } from './web-core/sources/AudioScheduledSourceNode.web';
export { default as BaseAudioContext } from './web-core/BaseAudioContext.web';
export { default as BiquadFilterNode } from './web-core/effects/BiquadFilterNode.web';
export { default as ChannelMergerNode } from './web-core/effects/channel_merger/ChannelMergerNode.web';
export { default as ChannelSplitterNode } from './web-core/effects/channel_splitter/ChannelSplitterNode.web';
export { default as DelayNode } from './web-core/effects/DelayNode.web';
export { default as GainNode } from './web-core/effects/GainNode.web';
export { default as MediaElementAudioSourceNode } from './web-core/sources/MediaElementAudioSourceNode.web';
export type { MediaElementAudioSourceOptions } from './web-core/sources/MediaElementAudioSourceNode.web';
export { default as OscillatorNode } from './web-core/sources/OscillatorNode.web';
export { default as StereoPannerNode } from './web-core/effects/StereoPannerNode.web';
export { default as PannerNode } from './web-core/effects/PannerNode.web';
export { default as ConstantSourceNode } from './web-core/sources/ConstantSourceNode.web';
export { default as ConvolverNode } from './web-core/effects/ConvolverNode.web';
export { default as PeriodicWave } from './web-core/effects/PeriodicWave.web';
export { default as WaveShaperNode } from './web-core/effects/WaveShaperNode.web';
export { default as IIRFilterNode } from './web-core/effects/IIRFilterNode.web';
export {
  decodeAudioData,
  decodePCMInBase64,
  getAudioDuration,
  openAudioDecodeStream,
} from './web-core/decoding/AudioDecoder.web';
export { default as AudioDecodeStream } from './web-core/decoding/AudioDecodeStream.web';

export { LoadCustomWasm } from './web-core/custom';

// React components (Audio tag)
export * from './Audio';
export { default as Audio } from './Audio';
export { default as AudioControls } from './Audio/controls/AudioControls';

export function concatAudioFiles(
  _inputPaths: string[],
  _outputPath: string
): Promise<string> {
  return Promise.reject(notSupportedOnWeb('concatAudioFiles'));
}

export function encodeAudioData(
  _input: unknown,
  _options?: unknown
): Promise<never> {
  return Promise.reject(notSupportedOnWeb('encodeAudioData'));
}

export * from './types';
export * from './system/types';
export { default as FilePreset } from './utils/filePresets';
export {
  AudioBufferQueueSourceNode,
  AudioConsumer,
  AudioRecorder,
} from './web-core/NotSupportedOnWeb.web';

export * from './system/notification/types';
export type { default as AudioEventSubscription } from './events/AudioEventSubscription';

export {
  default as AudioManager,
  PlaybackNotificationManager,
  RecordingNotificationManager,
} from './system';

export {
  AudioApiError,
  IndexSizeError,
  InvalidAccessError,
  InvalidStateError,
  RangeError,
  NotSupportedError,
} from './errors';
