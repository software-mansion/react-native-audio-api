import { AudioApiError } from '../errors';
import { IAudioFileUtils } from '../jsi-interfaces';
import { AudioDurationInput } from '../types';
import { headersFromRequestInit } from '../utils';
import { assertUnsupportedDecodeStringFormats } from '../utils/validation';

class AudioFileUtils {
  private static instance: AudioFileUtils | null = null;
  protected readonly fileUtils: IAudioFileUtils;

  private constructor() {
    this.fileUtils = globalThis.__createAudioFileUtils();
  }

  public static getInstance(): AudioFileUtils {
    if (!AudioFileUtils.instance) {
      AudioFileUtils.instance = new AudioFileUtils();
    }
    return AudioFileUtils.instance;
  }

  public async concatAudioFilesInstance(
    inputPaths: string[],
    outputPath: string
  ): Promise<string> {
    if (!Array.isArray(inputPaths) || inputPaths.length === 0) {
      throw new AudioApiError(
        'concatAudioFiles requires at least one input path.'
      );
    }

    if (inputPaths.some((inputPath) => typeof inputPath !== 'string')) {
      throw new TypeError('concatAudioFiles input paths must be strings.');
    }

    if (typeof outputPath !== 'string' || outputPath.length === 0) {
      throw new AudioApiError('concatAudioFiles requires an output path.');
    }

    return this.fileUtils.concatAudioFiles(inputPaths, outputPath);
  }

  public async probeDurationInstance(
    input: ArrayBuffer | string,
    sampleRate?: number,
    headers?: Record<string, string>
  ): Promise<number> {
    try {
      return await this.fileUtils.probeDuration(input, sampleRate, headers);
    } catch (error) {
      throw new AudioApiError(
        `Audio duration metadata is unavailable: ${(error as Error).message}`
      );
    }
  }

  public async getAudioDurationInstance(
    input: AudioDurationInput,
    fetchOptions?: RequestInit
  ): Promise<number> {
    if (input instanceof ArrayBuffer) {
      return this.probeDurationInstance(input);
    }

    if (typeof input !== 'string') {
      throw new TypeError(
        'Input must be a local file path, remote URL, or ArrayBuffer.'
      );
    }

    assertUnsupportedDecodeStringFormats(input);

    const headers = headersFromRequestInit(fetchOptions);
    return this.probeDurationInstance(input, 0, headers);
  }
}

export async function concatAudioFiles(
  inputPaths: string[],
  outputPath: string
): Promise<string> {
  return AudioFileUtils.getInstance().concatAudioFilesInstance(
    inputPaths,
    outputPath
  );
}

export async function probeDuration(
  input: ArrayBuffer | string,
  sampleRate?: number,
  headers?: Record<string, string>
): Promise<number> {
  return AudioFileUtils.getInstance().probeDurationInstance(
    input,
    sampleRate,
    headers
  );
}

export async function getAudioDuration(
  input: AudioDurationInput,
  fetchOptions?: RequestInit
): Promise<number> {
  return AudioFileUtils.getInstance().getAudioDurationInstance(
    input,
    fetchOptions
  );
}
