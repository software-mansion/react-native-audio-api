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
  const createAudioContext = globalThis.createAudioContext;

  afterEach(() => {
    globalThis.createAudioContext = createAudioContext;
  });

  it.each(['game', 'voiceCommunication'] as const)(
    'forwards the Android %s output profile to native',
    (profile) => {
      const nativeContext = {} as IAudioContext;
      globalThis.createAudioContext = jest.fn(() => nativeContext);
      const AudioContext = require('../src/core/AudioContext')
        .default as typeof import('../src/core/AudioContext').default;

      expect(
        new AudioContext({
          sampleRate: 24000,
          androidOutputProfile: profile,
        })
      ).toBeInstanceOf(AudioContext);

      expect(globalThis.createAudioContext).toHaveBeenCalledWith(
        24000,
        undefined,
        profile
      );
    }
  );

  it('returns the native output timestamp unchanged', () => {
    const timestamp = { contextTime: 1.25, performanceTime: 98765.4 };
    const nativeContext = {
      getOutputTimestamp: jest.fn(() => timestamp),
    } as unknown as IAudioContext;
    globalThis.createAudioContext = jest.fn(() => nativeContext);
    const AudioContext = require('../src/core/AudioContext')
      .default as typeof import('../src/core/AudioContext').default;

    expect(new AudioContext().getOutputTimestamp()).toEqual(timestamp);
  });
});
