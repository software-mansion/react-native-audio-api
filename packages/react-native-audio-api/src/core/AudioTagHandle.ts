import type AudioNode from './AudioNode';

/** The `ref` of an `<Audio>` tag. */
export interface AudioTagHandle {
  /**
   * As on the web: resolves once playback starts; rejects with `AbortError`
   * when `pause()` or a new source interrupts it, or with the load error.
   */
  play: () => Promise<void>;
  pause: () => void;
  seekToTime: (seconds: number) => void;
  setVolume: (volume: number) => void;
  setMuted: (muted: boolean) => void;
  setPlaybackRate: (playbackRate: number) => void;
  setPreservesPitch: (preservesPitch: boolean) => void;
}

/**
 * What MediaElementAudioSourceNode uses to take over where the tag plays; not
 * public API.
 */
export interface InternalAudioTagHandle extends AudioTagHandle {
  /** The tag's media element node, or `null` until one is created. */
  getMediaElementSource: () => AudioNode | null;
  /**
   * Plays the tag through `mediaElementSource` instead of the context
   * destination, for good. The choice outlives the stream sources the tag
   * creates and replaces underneath.
   */
  setMediaElementSource: (mediaElementSource: AudioNode) => void;
}
