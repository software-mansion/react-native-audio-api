/* eslint-disable @typescript-eslint/no-var-requires */

import type { IAudioBuffer, IAudioDecoder } from '../src/jsi-interfaces';

type AudioDecoderExports = typeof import('../src/decoding/AudioDecoder');

const mockReadAsset = jest.fn();

jest.mock('react-native', () => ({
  Image: { resolveAssetSource: jest.fn() },
  Platform: { OS: 'android' },
  TurboModuleRegistry: {
    get: jest.fn(() => ({
      install: jest.fn(),
      readAndroidReleaseAssetBytesAsBase64: mockReadAsset,
    })),
  },
}));

const decodedBuffer = {
  length: 1,
  duration: 1,
  sampleRate: 48000,
  numberOfChannels: 1,
  getChannelData: jest.fn(),
} as unknown as IAudioBuffer;

describe('decodeAudioData in an Android release build', () => {
  const originalDev = (globalThis as { __DEV__?: boolean }).__DEV__;
  let decoder: jest.Mocked<IAudioDecoder>;
  let decodeAudioData: AudioDecoderExports['decodeAudioData'];

  beforeEach(() => {
    jest.resetModules();
    (globalThis as { __DEV__?: boolean }).__DEV__ = false;
    mockReadAsset.mockReset().mockResolvedValue('AAAA');
    decoder = {
      decodeWithMemoryBlock: jest.fn().mockResolvedValue(decodedBuffer),
      decodeWithFilePath: jest.fn().mockResolvedValue(decodedBuffer),
      decodeWithPCMInBase64: jest.fn(),
      openStreamWithMemoryBlock: jest.fn(),
      openStreamWithFilePath: jest.fn(),
    };
    globalThis.__createAudioDecoder = jest.fn(() => decoder);
    require('../src/react-native/registerModule');
    ({ decodeAudioData } =
      require('../src/decoding/AudioDecoder') as AudioDecoderExports);
  });

  afterEach(() => {
    (globalThis as { __DEV__?: boolean }).__DEV__ = originalDev;
  });

  // An absolute path used to be looked up as a res/raw resource name and fail.
  it('opens an absolute path as a file', async () => {
    const path = '/data/user/0/com.example/cache/AudioAPI/take one.m4a';
    await decodeAudioData(path);

    expect(decoder.decodeWithFilePath).toHaveBeenCalledWith(path, 0);
    expect(mockReadAsset).not.toHaveBeenCalled();
  });

  it('opens a file:// URI as a file', async () => {
    const url = 'file:///data/user/0/com.example/cache/take%20one.m4a';
    await decodeAudioData(url);

    expect(decoder.decodeWithFilePath).toHaveBeenCalledWith(url, 0);
    expect(mockReadAsset).not.toHaveBeenCalled();
  });

  it('reads a bundled asset name through the asset reader', async () => {
    await decodeAudioData('assets_voice_sample');

    expect(mockReadAsset).toHaveBeenCalledWith('assets_voice_sample');
    expect(decoder.decodeWithMemoryBlock).toHaveBeenCalled();
    expect(decoder.decodeWithFilePath).not.toHaveBeenCalled();
  });
});
