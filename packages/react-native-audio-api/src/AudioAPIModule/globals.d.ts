import type {
  IAudioConsumer,
  IAudioContext,
  IAudioDecoder,
  IAudioEncoder,
  IAudioEventEmitter,
  IAudioFileUtils,
  IAudioRecorder,
  IAudioRecorderCallbackOptions,
  IAudioBuffer,
  IOfflineAudioContext,
} from '../jsi-interfaces';
import type {
  AndroidOutputProfile,
  AudioContextLatencyCategory,
  AudioRecorderOptions,
  FileInfo,
} from '../types';

declare global {
  var createAudioContext: (
    sampleRate: number,
    latencyHint?: AudioContextLatencyCategory,
    androidOutputProfile?: AndroidOutputProfile
  ) => IAudioContext;
  var createOfflineAudioContext: (
    numberOfChannels: number,
    length: number,
    sampleRate: number
  ) => IOfflineAudioContext;

  var createAudioRecorder: (options: AudioRecorderOptions) => IAudioRecorder;

  var createAudioReadyConsumer: (
    options: IAudioRecorderCallbackOptions
  ) => IAudioConsumer;

  var isRecordingOngoing: (() => boolean) | undefined;

  var consumeLastRecordingResult: (() => FileInfo | null) | undefined;

  var createAudioBuffer: (
    numberOfChannels: number,
    length: number,
    sampleRate: number
  ) => IAudioBuffer;

  var createAudioDecoder: () => IAudioDecoder;

  var createAudioEncoder: () => IAudioEncoder;

  var createAudioFileUtils: () => IAudioFileUtils;

  var AudioEventEmitter: IAudioEventEmitter;
}
