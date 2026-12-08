import type AudioNode from './AudioNode';

export interface AudioTagHandle {
  play: () => void;
  pause: () => void;
  seekToTime: (seconds: number) => void;
  setVolume: (volume: number) => void;
  setMuted: (muted: boolean) => void;
  setPlaybackRate: (playbackRate: number) => void;
}

/**
 * Internal handle surface MediaElementAudioSourceNode uses to take over where
 * the tag plays. Not exported from the package public API.
 */
export interface InternalAudioTagHandle extends AudioTagHandle {
  /** The tag's media element node, or `null` until one is created. */
  getMediaElementSource: () => AudioNode | null;
  /**
   * Plays the tag through `mediaElementSource` instead of the context
   * destination, for good. The choice outlives the file sources the tag creates
   * and replaces underneath.
   */
  setMediaElementSource: (mediaElementSource: AudioNode) => void;
}
