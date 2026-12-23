import type { IAudioContext } from '../src/jsi-interfaces';

jest.mock('react-native', () => ({
  TurboModuleRegistry: {
    get: jest.fn(() => ({
      install: jest.fn(),
      getDevicePreferredSampleRate: jest.fn(() => 44100),
    })),
  },
}));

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

  it.each(['game', 'voiceCommunication'] as const)(
    'forwards the Android %s output profile to native',
    (profile) => {
      const nativeContext = {} as IAudioContext;
      globalThis.__createAudioContext = jest.fn(() => nativeContext);
      require('../src/react-native/registerModule');
      const AudioContext = require('../src/core/AudioContext')
        .default as typeof import('../src/core/AudioContext').default;

      expect(
        new AudioContext({
          sampleRate: 24000,
          androidOutputProfile: profile,
        })
      ).toBeInstanceOf(AudioContext);

      expect(globalThis.__createAudioContext).toHaveBeenCalledWith(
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
    globalThis.__createAudioContext = jest.fn(() => nativeContext);
    require('../src/react-native/registerModule');
    const AudioContext = require('../src/core/AudioContext')
      .default as typeof import('../src/core/AudioContext').default;

    expect(new AudioContext().getOutputTimestamp()).toEqual(timestamp);
  });
});
