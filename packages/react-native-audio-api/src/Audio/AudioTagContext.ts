import { createContext, useContext } from 'react';
import type { AudioTagPlaybackState, PreloadType } from './types';

export type AudioComponentContextType = {
  play: () => void;
  pause: () => void;
  seekToTime: (seconds: number) => void;
  setVolume: (volume: number) => void;
  setMuted: (muted: boolean) => void;

  ready: boolean;
  volume: number;
  muted: boolean;
  playbackState: AudioTagPlaybackState;
  duration: number;
  autoPlay: boolean;
  loop: boolean;
  preload: PreloadType;
  playbackRate: number;
  preservesPitch: boolean;
};

export const AudioComponentContext = createContext<
  AudioComponentContextType | undefined
>(undefined);

/**
 * The playback position, kept out of `AudioComponentContextType` because it
 * changes several times a second during playback: only the components that show
 * progress should re-render at that rate.
 */
export type AudioProgressContextType = {
  /** Playback position in seconds. */
  currentTime: number;
  /** Track length in seconds, or `0` while it is unknown. */
  duration: number;
};

export const AudioProgressContext = createContext<
  AudioProgressContextType | undefined
>(undefined);

export function useAudioTagProgress(): AudioProgressContextType {
  const progress = useContext(AudioProgressContext);

  if (progress === undefined) {
    throw new Error(
      'useAudioTagProgress must be used within an <Audio> component.'
    );
  }

  return progress;
}

export function useAudioTagContext(): AudioComponentContextType {
  const context = useContext(AudioComponentContext);

  if (context === undefined) {
    throw new Error(
      'useAudioTagContext must be used within an <Audio> component.'
    );
  }

  return context;
}
