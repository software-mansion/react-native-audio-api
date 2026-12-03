import { registerAudioAPIModule } from '../src/AudioAPIModule';
import type { AudioAPIModule } from '../src/AudioAPIModule';
import type { IAudioContext } from '../src/jsi-interfaces';

registerAudioAPIModule({
  native: { install: jest.fn(), getDevicePreferredSampleRate: () => 44100 },
} as unknown as AudioAPIModule);

jest.mock('../src/core/BaseAudioContext', () => {
  return class BaseAudioContext {
    context: unknown;
    audioEventEmitter = {
      addAudioEventListener: () => ({ subscriptionId: '0' }),
    };

    constructor(context: unknown) {
      this.context = context;
    }
  };
});

describe('AudioContext options', () => {
  const createAudioContext = globalThis.__createAudioContext;

  afterEach(() => {
    globalThis.__createAudioContext = createAudioContext;
  });

  it('forwards the Android voice communication output profile to native', () => {
    const nativeContext = {} as IAudioContext;
    globalThis.__createAudioContext = jest.fn(() => nativeContext);
    const AudioContext = require('../src/core/AudioContext')
      .default as typeof import('../src/core/AudioContext').default;

    expect(
      new AudioContext({
        sampleRate: 24000,
        androidOutputProfile: 'voiceCommunication',
      })
    ).toBeInstanceOf(AudioContext);

    expect(globalThis.__createAudioContext).toHaveBeenCalledWith(
      24000,
      undefined,
      'voiceCommunication'
    );
  });

  it('returns the native output timestamp unchanged', () => {
    const timestamp = { contextTime: 1.25, performanceTime: 98765.4 };
    const nativeContext = {
      getOutputTimestamp: jest.fn(() => timestamp),
    } as unknown as IAudioContext;
    globalThis.__createAudioContext = jest.fn(() => nativeContext);
    const AudioContext = require('../src/core/AudioContext')
      .default as typeof import('../src/core/AudioContext').default;

    expect(new AudioContext().getOutputTimestamp()).toEqual(timestamp);
  });
});
