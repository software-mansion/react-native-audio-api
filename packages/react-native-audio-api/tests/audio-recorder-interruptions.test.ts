/**
 * `AudioRecorder.observeRecordingInterruptions` keeps one callback, and turns
 * the native observer off and on again to replace it, since native reports an
 * ongoing interruption only when turned on.
 */

import AudioRecorder from '../src/core/inputs/AudioRecorder';

const mockListeners = new Set<(event: unknown) => void>();
const mockObserve = jest.fn();

jest.mock('../src/system/systemEvents', () => ({
  __esModule: true,
  default: {
    addAudioEventListener: (_: string, listener: (event: unknown) => void) => {
      mockListeners.add(listener);
      return { remove: () => mockListeners.delete(listener) };
    },
  },
}));
jest.mock('../src/module', () => ({
  audioAPIModule: () => ({
    native: {
      observeRecordingInterruptions: (enabled: boolean) => mockObserve(enabled),
    },
  }),
}));

const emit = (source: string) => {
  const event = { type: 'began', shouldResume: false, source };
  mockListeners.forEach((listener) => listener(event));
  return event;
};

describe('AudioRecorder.observeRecordingInterruptions', () => {
  it('passes on only recording interruptions, to the latest callback', () => {
    const first = jest.fn();
    const second = jest.fn();

    AudioRecorder.observeRecordingInterruptions(first);
    emit('audio');
    expect(first).not.toHaveBeenCalled();
    const event = emit('recording');
    expect(first).toHaveBeenCalledWith(event);

    AudioRecorder.observeRecordingInterruptions(second);
    emit('recording');
    expect(first).toHaveBeenCalledTimes(1);
    expect(second).toHaveBeenCalledTimes(1);

    AudioRecorder.observeRecordingInterruptions(null);
    AudioRecorder.observeRecordingInterruptions(null);
    expect(mockListeners.size).toBe(0);
    expect(mockObserve.mock.calls).toEqual([[true], [false], [true], [false]]);
  });
});
