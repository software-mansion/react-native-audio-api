import type { AudioContext } from 'nitro-audio-api';

export interface SoundEngine {
  audioContext: AudioContext;
  tone: number;
  decay: number;
  volume: number;
  play: (time: number) => void;
}
