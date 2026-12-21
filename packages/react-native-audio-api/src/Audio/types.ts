import { ReactNode } from 'react';
import type BaseAudioContext from '../core/BaseAudioContext';
import type AudioNode from '../core/AudioNode';

export interface AudioURISource {
  uri?: string | undefined;
  headers?: { [key: string]: string } | undefined;
}

export type AudioRequireSource = number;

export interface TimeRanges {
  length: number;
  start(index: number): number;
  end(index: number): number;
}

export type AudioSource = AudioURISource | AudioRequireSource | string;

export type PreloadType = 'auto' | 'metadata' | 'none';

/**
 * `'buffering'` is a sub-state of `'playing'` — stalled on decoded data. See
 * `onWaiting`/`onPlaying`.
 */
export type AudioTagPlaybackState = 'idle' | 'playing' | 'paused' | 'buffering';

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
 * Internal handle surface MediaElementAudioSourceNode uses to take over where
 * the tag plays. Not exported from the package public API.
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

interface AudioControlProps {
  autoPlay: boolean;
  controls: boolean;
  loop: boolean;
  /**
   * Whether the tag starts muted. Read once, when the tag mounts, like the HTML
   * `muted` attribute: use `setMuted` to change it afterwards.
   */
  muted: boolean;
  preload: PreloadType;
  /**
   * When true, download the full remote file instead of streaming via HTTP
   * ranges. Native only — ignored on web.
   */
  forceDownload: boolean;
  source: AudioSource;
  children?: ReactNode;
  /**
   * Native only. A tag given none plays through a context shared with the other
   * such tags.
   */
  context?: BaseAudioContext;
}

interface AudioEventProps {
  onLoadStart: () => void;
  onLoad: () => void;
  onError: (error: Error) => void;
  onPositionChange: (seconds: number) => void;
  onEnded: () => void;
  onPlay: () => void;
  onPause: () => void;
  /**
   * Fires when the volume or the muted state changes. `volume` is the level set
   * with `setVolume`, kept while muted.
   */
  onVolumeChange: (volume: number, muted: boolean) => void;
  /**
   * Fires when the playback rate changes, including the reset to `1` when a new
   * source is loaded — mirrors HTML media's `ratechange`.
   */
  onRateChange: (playbackRate: number) => void;
  /**
   * Fires on a genuine stall (not a deliberate pause) — mirrors HTML media's
   * `waiting`.
   */
  onWaiting: () => void;
  /**
   * Fires when playback resumes after `onWaiting` — mirrors HTML media's
   * `playing`.
   */
  onPlaying: () => void;
}

export interface AudioPropsBase extends AudioControlProps, AudioEventProps {}

export type AudioProps = Partial<AudioPropsBase> & { source: AudioSource };

/** What the tag shows: one snapshot, replaced whenever any field changes. */
export interface AudioTagState {
  readonly ready: boolean;
  readonly playbackState: AudioTagPlaybackState;
  /** Track length in seconds, or `0` while it is unknown. */
  readonly duration: number;
  readonly volume: number;
  readonly muted: boolean;
  readonly playbackRate: number;
  readonly preservesPitch: boolean;
}

/**
 * The playback position, apart from `AudioTagState` because it changes several
 * times a second during playback.
 */
export interface AudioTagProgress {
  /** Playback position in seconds. */
  readonly currentTime: number;
  /** Track length in seconds, or `0` while it is unknown. */
  readonly duration: number;
}
