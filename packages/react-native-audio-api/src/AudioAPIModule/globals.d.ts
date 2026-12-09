import type {
  IAudioConsumer,
  IAudioContext,
  IAudioDecoder,
  IAudioEncoder,
  IAudioEventEmitter,
  IAudioFileUtils,
  IAudioRecorder,
  IAudioRecorderCallbackOptions,
  IAudioManager,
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
  var __createAudioContext: (
    sampleRate: number,
    latencyHint?: AudioContextLatencyCategory,
    androidOutputProfile?: AndroidOutputProfile
  ) => IAudioContext;
  var __createOfflineAudioContext: (
    numberOfChannels: number,
    length: number,
    sampleRate: number
  ) => IOfflineAudioContext;

  var __createAudioRecorder: (options: AudioRecorderOptions) => IAudioRecorder;

  var __createAudioReadyConsumer: (
    options: IAudioRecorderCallbackOptions
  ) => IAudioConsumer;

  var __isRecordingOngoing: (() => boolean) | undefined;

  var __consumeLastRecordingResult: (() => FileInfo | null) | undefined;

  var __createAudioBuffer: (
    numberOfChannels: number,
    length: number,
    sampleRate: number
  ) => IAudioBuffer;

  var __createAudioDecoder: () => IAudioDecoder;

  var __createAudioEncoder: () => IAudioEncoder;

  var __createAudioFileUtils: () => IAudioFileUtils;

  var __AudioEventEmitter: IAudioEventEmitter;
  var __AudioManager: IAudioManager;
}
