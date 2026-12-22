import { AudioApiError } from '../errors';
import { IAudioEncoder } from '../jsi-interfaces';
import { AudioEncoderOptions, EncodedFileInfo } from '../types';
import FilePreset, { withDefaultEncoderOptions } from '../utils/filePresets';
import AudioBuffer from '../audiodata/AudioBuffer';

class AudioEncoder {
  private static instance: AudioEncoder | null = null;
  protected readonly encoder: IAudioEncoder;

  private constructor() {
    this.encoder = globalThis.__createAudioEncoder();
  }

  public static getInstance(): AudioEncoder {
    if (!AudioEncoder.instance) {
      AudioEncoder.instance = new AudioEncoder();
    }

    return AudioEncoder.instance;
  }

  public async encodeAudioDataInstance(
    input: AudioBuffer | AudioBuffer[],
    options: AudioEncoderOptions = {}
  ): Promise<EncodedFileInfo> {
    const buffers = Array.isArray(input) ? input : [input];

    if (buffers.length === 0) {
      throw new AudioApiError(
        'encodeAudioData requires at least one AudioBuffer.'
      );
    }

    try {
      return this.encoder.encode(
        buffers.map((buffer) => buffer.buffer),
        withDefaultEncoderOptions({
          ...options,
          channelCount: options.channelCount ?? 0,
          preset: options.preset ?? { ...FilePreset.High, sampleRate: 0 },
        })
      );
    } finally {
      // Native snapshotted the samples, cutting off the views handed out so far. It may have
      // snapshotted some before throwing on a later argument, so this runs either way.
      buffers.forEach((buffer) => buffer.invalidateChannelDataCache());
    }
  }
}

/**
 * Encodes one or more AudioBuffers, back to back, into a single audio file.
 * Buffers may differ in sample rate and channel count; each is resampled and
 * remixed to the file's.
 *
 * @param input - The buffer, or the buffers in playback order. Must not be an
 *   empty array.
 * @param options - Format, quality and output location of the file; see
 *   {@link AudioEncoderOptions} for the defaults.
 * @returns The written file's `file://` path, size and duration. Rejects with
 *   an {@link AudioApiError} when `input` is empty, and with the native error
 *   when the arguments are invalid or the file cannot be encoded or written.
 */
export async function encodeAudioData(
  input: AudioBuffer | AudioBuffer[],
  options?: AudioEncoderOptions
): Promise<EncodedFileInfo> {
  return AudioEncoder.getInstance().encodeAudioDataInstance(input, options);
}
