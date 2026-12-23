import type { AudioTagHandle } from '../core/AudioTagHandle';
import type { AudioProps, AudioTagProgress, AudioTagState } from './types';

export type Playback = 'idle' | 'playing' | 'paused';
type Listener = () => void;

/**
 * State and React subscription shared by the native and web tag controllers. A
 * controller owns every value the tag shows; React reads it with
 * `useSyncExternalStore`, so the component holds no state of its own.
 */
export default abstract class AudioTagControllerBase {
  private state: AudioTagState;
  private progress: AudioTagProgress = { currentTime: 0, duration: 0 };
  private readonly listeners = new Set<Listener>();
  protected playback: Playback = 'idle';
  private buffering = false;

  abstract readonly handle: AudioTagHandle;

  /**
   * @param props - The props of the latest commit. Handlers are called from
   *   here, so they need no stable identity. `muted` is read here and never
   *   again, like the HTML attribute.
   */
  constructor(protected props: AudioProps) {
    this.state = {
      ready: false,
      playbackState: 'idle',
      duration: 0,
      volume: 1,
      muted: props.muted ?? false,
      playbackRate: 1,
      preservesPitch: true,
    };
  }

  /** Follows the props. Called in a layout effect after every commit. */
  abstract update(props: AudioProps): void;
  /** Starts the preload the last `update` asked for. Called after every commit. */
  abstract preload(): void;
  /** Releases what the tag holds. A later `update` starts over. */
  abstract unmount(): void;

  subscribe = (listener: Listener): (() => void) => {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  };

  getState = (): AudioTagState => this.state;

  getProgress = (): AudioTagProgress => this.progress;

  protected setState(
    partial: Partial<Omit<AudioTagState, 'playbackState'>>
  ): void {
    this.publish(partial);
  }

  protected setPlayback(playback: Playback): void {
    this.playback = playback;
    this.publishPlaybackState();
  }

  protected setBuffering(buffering: boolean): void {
    this.buffering = buffering;
    this.publishPlaybackState();
  }

  protected setCurrentTime(currentTime: number): void {
    if (currentTime === this.progress.currentTime) {
      return;
    }
    this.progress = { ...this.progress, currentTime };
    this.notify();
  }

  private publishPlaybackState(): void {
    this.publish({
      playbackState:
        this.playback === 'playing' && this.buffering
          ? 'buffering'
          : this.playback,
    });
  }

  private publish(partial: Partial<AudioTagState>): void {
    const prev = this.state;
    const next = { ...prev, ...partial };
    const keys = Object.keys(partial) as (keyof AudioTagState)[];
    if (keys.every((key) => Object.is(prev[key], next[key]))) {
      return;
    }
    this.state = next;

    if (next.duration !== this.progress.duration) {
      this.progress = { ...this.progress, duration: next.duration };
    }
    if (prev.volume !== next.volume || prev.muted !== next.muted) {
      this.props.onVolumeChange?.(next.volume, next.muted);
    }
    if (prev.playbackRate !== next.playbackRate) {
      this.props.onRateChange?.(next.playbackRate);
    }
    this.notify();
  }

  /**
   * One set for both snapshots: React re-renders only for the one whose object
   * changed.
   */
  private notify(): void {
    this.listeners.forEach((listener) => listener());
  }
}
