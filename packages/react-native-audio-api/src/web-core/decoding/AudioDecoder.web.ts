import { AudioApiError } from '../../errors';
import {
  AudioDecodeStreamOptions,
  AudioDurationInput,
  DecodeDataInput,
} from '../../types';
import { base64ToArrayBuffer } from '../../utils';
import {
  assertSupportedSampleRate,
  assertValidDecodeStreamSampleRate,
} from '../../utils/validation';
import AudioBuffer from '../audiodata/AudioBuffer.web';
import AudioDecodeStream from './AudioDecodeStream.web';

const MAX_INT16_VALUE = 32768.0;

class AudioDecoder {
  private static instance: AudioDecoder | null = null;

  // keep it a singleton pattern
  // eslint-disable-next-line no-useless-constructor
  private constructor() {}

  public static getInstance(): AudioDecoder {
    if (!AudioDecoder.instance) {
      AudioDecoder.instance = new AudioDecoder();
    }

    return AudioDecoder.instance;
  }

  private async decodeAudioDataImplementation(
    input: DecodeDataInput,
    sampleRate?: number,
    fetchOptions?: RequestInit
  ): Promise<AudioBuffer | null | undefined> {
    const rate = sampleRate ?? 0;

    if (input instanceof ArrayBuffer) {
      return this.decodeFromArrayBuffer(input, rate);
    }

    if (typeof input !== 'string') {
      throw TypeError(
        'Input must be either an ArrayBuffer or a valid string URL path'
      );
    }

    return this.decodeFromRemoteUrl(input, rate, fetchOptions);
  }

  private async decodeFromArrayBuffer(
    arrayBuffer: ArrayBuffer,
    sampleRate: number
  ): Promise<AudioBuffer> {
    const targetRate = sampleRate > 0 ? sampleRate : 44100;
    assertSupportedSampleRate(targetRate);
    // The browser context, not the wrapper: importing a context subclass here
    // would close the BaseAudioContext -> AudioDecoder import cycle.
    const context = new window.OfflineAudioContext(1, 1, targetRate);
    return new AudioBuffer(await context.decodeAudioData(arrayBuffer));
  }

  private async decodeFromRemoteUrl(
    url: string,
    sampleRate: number,
    fetchOptions?: RequestInit
  ): Promise<AudioBuffer> {
    const response = await fetch(url, fetchOptions);
    if (!response.ok) {
      throw new AudioApiError(
        `Failed to download audio data: HTTP ${response.status}`
      );
    }
    return this.decodeFromArrayBuffer(await response.arrayBuffer(), sampleRate);
  }

  public async decodeAudioDataInstance(
    input: DecodeDataInput,
    sampleRate?: number,
    fetchOptions?: RequestInit
  ): Promise<AudioBuffer> {
    const audioBuffer = await this.decodeAudioDataImplementation(
      input,
      sampleRate,
      fetchOptions
    );

    if (!audioBuffer) {
      throw new AudioApiError('Failed to decode audio data.');
    }

    return audioBuffer;
  }

  public async openDecodeStreamInstance(
    input: DecodeDataInput,
    options: AudioDecodeStreamOptions = {}
  ): Promise<AudioDecodeStream> {
    assertValidDecodeStreamSampleRate(options.sampleRate);

    const decoded = await this.decodeAudioDataInstance(
      input,
      options.sampleRate,
      options.fetchOptions
    );
    return new AudioDecodeStream(decoded);
  }

  public async decodePCMInBase64Instance(
    base64String: string,
    inputSampleRate: number,
    inputChannelCount: number,
    interleaved: boolean
  ): Promise<AudioBuffer> {
    try {
      const arrayBuffer = base64ToArrayBuffer(base64String);
      // map as 16 bits
      const int16samples = new Int16Array(arrayBuffer);
      const totalSampleCount = int16samples.length;
      const frameCount = totalSampleCount / inputChannelCount;

      const buffer = new AudioBuffer({
        numberOfChannels: inputChannelCount,
        length: frameCount,
        sampleRate: inputSampleRate,
      });

      // deinterleave
      let outIndex: number;
      for (let channel = 0; channel < inputChannelCount; channel++) {
        const channelData = buffer.getChannelData(channel);
        for (let frameIndex = 0; frameIndex < frameCount; frameIndex++) {
          outIndex = interleaved
            ? channel + frameIndex * inputChannelCount // Ch1, Ch2, Ch1, Ch2, ...
            : frameIndex + channel * frameCount; // Ch1, Ch1, Ch1, ..., Ch2, Ch2, Ch2, ...

          // normalize
          channelData[frameIndex] = int16samples[outIndex] / MAX_INT16_VALUE;
        }
      }
      return Promise.resolve(buffer);
    } catch {
      throw new AudioApiError('Failed to decode PCM data.');
    }
  }

  private loadDurationFromAudioElement(input: string): Promise<number> {
    if (typeof globalThis.Audio !== 'function') {
      return Promise.reject(
        new AudioApiError('getAudioDuration requires HTMLAudioElement support.')
      );
    }

    return new Promise((resolve, reject) => {
      const audio = new globalThis.Audio();
      let settled = false;

      const cleanup = () => {
        audio.removeEventListener('loadedmetadata', handleLoadedMetadata);
        audio.removeEventListener('error', handleError);
        audio.src = '';
        audio.load();
      };

      const settle = (callback: () => void) => {
        if (settled) {
          return;
        }

        settled = true;
        cleanup();
        callback();
      };

      const handleLoadedMetadata = () => {
        const duration = audio.duration;

        if (Number.isFinite(duration) && duration >= 0) {
          settle(() => resolve(duration));
          return;
        }

        settle(() =>
          reject(new AudioApiError('Audio duration metadata is unavailable'))
        );
      };

      const handleError = () => {
        const errorMessage = audio.error?.message
          ? `: ${audio.error.message}`
          : '';
        settle(() =>
          reject(
            new AudioApiError(`Failed to load audio metadata${errorMessage}`)
          )
        );
      };

      audio.preload = 'metadata';
      audio.addEventListener('loadedmetadata', handleLoadedMetadata);
      audio.addEventListener('error', handleError);
      audio.src = input;
      audio.load();
    });
  }

  public getAudioDurationInstance(input: AudioDurationInput): Promise<number> {
    if (input instanceof ArrayBuffer) {
      const blob = new Blob([input]);
      const objectUrl = URL.createObjectURL(blob);

      return this.loadDurationFromAudioElement(objectUrl).finally(() => {
        URL.revokeObjectURL(objectUrl);
      });
    }

    if (typeof input !== 'string') {
      return Promise.reject(
        new TypeError(
          'Input must be a local file path, remote URL, or ArrayBuffer.'
        )
      );
    }

    return this.loadDurationFromAudioElement(input);
  }
}

export async function decodeAudioData(
  input: DecodeDataInput,
  sampleRate?: number,
  fetchOptions?: RequestInit
): Promise<AudioBuffer> {
  return AudioDecoder.getInstance().decodeAudioDataInstance(
    input,
    sampleRate,
    fetchOptions
  );
}

export async function openAudioDecodeStream(
  input: DecodeDataInput,
  options?: AudioDecodeStreamOptions
): Promise<AudioDecodeStream> {
  return AudioDecoder.getInstance().openDecodeStreamInstance(input, options);
}

export async function decodePCMInBase64(
  base64String: string,
  inputSampleRate: number,
  inputChannelCount: number,
  isInterleaved: boolean = true
): Promise<AudioBuffer> {
  return AudioDecoder.getInstance().decodePCMInBase64Instance(
    base64String,
    inputSampleRate,
    inputChannelCount,
    isInterleaved
  );
}

export function getAudioDuration(input: AudioDurationInput): Promise<number> {
  return AudioDecoder.getInstance().getAudioDurationInstance(input);
}
