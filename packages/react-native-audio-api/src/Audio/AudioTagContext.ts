import { createContext, useContext } from 'react';
import type { AudioTagProgress, AudioTagState, PreloadType } from './types';

export type AudioComponentContextType = AudioTagState & {
  play: () => Promise<void>;
  pause: () => void;
  seekToTime: (seconds: number) => void;
  setVolume: (volume: number) => void;
  setMuted: (muted: boolean) => void;
  setPlaybackRate: (playbackRate: number) => void;
  setPreservesPitch: (preservesPitch: boolean) => void;

  autoPlay: boolean;
  loop: boolean;
  preload: PreloadType;
};

export const AudioComponentContext = createContext<
  AudioComponentContextType | undefined
>(undefined);

/**
 * Apart from `AudioComponentContext` because the position changes several times
 * a second during playback: only the components that show progress should
 * re-render at that rate.
 */
export const AudioProgressContext = createContext<AudioTagProgress | undefined>(
  undefined
);

export function useAudioTagProgress(): AudioTagProgress {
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
