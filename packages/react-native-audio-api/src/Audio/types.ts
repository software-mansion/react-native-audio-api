import { ReactNode } from 'react';
import type BaseAudioContext from '../core/BaseAudioContext';
import type AudioNode from '../core/AudioNode';

export interface AudioURISource {
  uri?: string | undefined;
  // bundle?: string | undefined;
  // method?: string | undefined;
  headers?: { [key: string]: string } | undefined;
  // cache?: 'default' | 'reload' | 'force-cache' | 'only-if-cached' | undefined;
  // body?: string | undefined;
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
   * destination, for good. The choice outlives the stream sources the tag
   * creates and replaces underneath.
   */
  setMediaElementSource: (mediaElementSource: AudioNode) => void;
}

interface AudioControlProps {
  autoPlay: boolean;
  controls: boolean; // TBD: should we support control display at all?
  loop: boolean;
  muted: boolean;
  preload: PreloadType;
  /**
   * When true, download the full remote file instead of streaming via HTTP
   * ranges. Native only — ignored on web.
   */
  forceDownload: boolean;
  source: AudioSource;
  playbackRate: number;
  preservesPitch: boolean;
  volume: number;
  children?: ReactNode;
  context?: BaseAudioContext; // optional on web, since web do not use AudioContext for audio tag
}

interface AudioEventProps {
  onLoadStart: () => void;
  onLoad: () => void;
  onError: (error: Error) => void;
  onPositionChange: (seconds: number) => void;
  onEnded: () => void;
  onPlay: () => void;
  onPause: () => void;
  /** Receives the audible volume: `0` while muted. */
  onVolumeChange: (volume: number) => void;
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
