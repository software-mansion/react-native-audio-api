import type { AudioTagHandle } from '../core/AudioTagHandle';
import { InvalidStateError } from '../errors';
import AudioTagControllerBase from './AudioTagControllerBase';
import type { AudioProps } from './types';
import { assertValidVolume, clampToTrack, resolveSourcePath } from './utils';

/**
 * Web `<Audio>`: drives an `<audio>` element. The element owns volume, muted
 * and playback rate; this controller writes them and mirrors its events back.
 */
export default class AudioTagController extends AudioTagControllerBase {
  private element: HTMLAudioElement | null = null;
  private path = '';

  readonly handle: AudioTagHandle = {
    play: () => this.play(),
    pause: () => this.element?.pause(),
    seekToTime: (seconds) => this.seekToTime(seconds),
    setVolume: (volume) => {
      // Checked here as well: before the element exists nothing else would.
      assertValidVolume(volume);
      this.write('volume', volume);
    },
    setMuted: (muted) => this.write('muted', muted),
    // Written to the element straight away, so that a rate the browser
    // rejects throws to the caller.
    setPlaybackRate: (rate) => this.write('playbackRate', rate),
    setPreservesPitch: (preservesPitch) => {
      // The element fires no event for it.
      if (this.element) {
        this.element.preservesPitch = preservesPitch;
      }
      this.setState({ preservesPitch });
    },
  };

  private readonly elementListeners: Record<string, () => void> = {
    loadstart: () => {
      this.setState({ ready: false });
      this.props.onLoadStart?.();
    },
    loadeddata: () => {
      this.setState({ ready: true });
      this.props.onLoad?.();
    },
    durationchange: () => {
      // NaN before metadata loads, Infinity for a live stream; the tag reports
      // an unknown duration as 0.
      const { duration } = this.element!;
      this.setState({ duration: Number.isFinite(duration) ? duration : 0 });
    },
    timeupdate: () => {
      const { currentTime } = this.element!;
      this.setCurrentTime(currentTime);
      this.props.onPositionChange?.(currentTime);
    },
    volumechange: () => {
      const { volume, muted } = this.element!;
      this.setState({ volume, muted });
    },
    // The browser resets the rate when it loads a new source.
    ratechange: () => {
      this.setState({ playbackRate: this.element!.playbackRate });
    },
    play: () => {
      this.setPlayback('playing');
      this.props.onPlay?.();
    },
    pause: () => {
      if (this.playback === 'playing') {
        this.setPlayback('paused');
      }
      this.setBuffering(false);
      this.props.onPause?.();
    },
    ended: () => {
      this.setPlayback('idle');
      this.setCurrentTime(this.getState().duration);
      this.setBuffering(false);
      this.props.onEnded?.();
    },
    error: () => {
      this.setState({ ready: false });
      this.props.onError?.(
        new Error(
          this.element?.error?.message || 'Failed to load audio element source'
        )
      );
    },
    waiting: () => {
      this.setBuffering(true);
      this.props.onWaiting?.();
    },
    playing: () => {
      this.setBuffering(false);
      this.props.onPlaying?.();
    },
  };

  /** Ref callback of the rendered `<audio>` element. */
  attachElement = (element: HTMLAudioElement | null): void => {
    const prev = this.element;
    for (const [type, listener] of Object.entries(this.elementListeners)) {
      prev?.removeEventListener(type, listener);
      element?.addEventListener(type, listener);
    }
    this.element = element;
    if (!element) {
      return;
    }

    const { volume, muted, playbackRate, preservesPitch } = this.getState();
    element.volume = volume;
    element.muted = muted;
    element.playbackRate = playbackRate;
    element.preservesPitch = preservesPitch;
    this.path = '';
    this.applyOptions();
  };

  update(props: AudioProps): void {
    if (typeof props.source === 'number') {
      throw new Error('Asset source is not supported on web');
    }
    this.props = props;
    this.applyOptions();
  }

  /** The `<audio>` element preloads by itself. */
  preload(): void {}

  unmount(): void {}

  private applyOptions(): void {
    const { element, props } = this;
    if (!element) {
      return;
    }
    element.loop = props.loop ?? false;
    element.autoplay = props.autoPlay ?? false;
    element.preload = props.preload || 'auto';

    // Assigned only when it changes: assigning `src` reloads the element.
    const path = resolveSourcePath(props.source);
    if (path !== this.path) {
      this.path = path;
      element.src = path;
      // The browser stops a playing element for the new source without a
      // `pause` event.
      this.setPlayback('idle');
      this.setBuffering(false);
      this.setCurrentTime(0);
    }
  }

  private play(): Promise<void> {
    if (!this.element) {
      return Promise.reject(
        new InvalidStateError('play() was called before <Audio> mounted.')
      );
    }
    return this.element.play();
  }

  private seekToTime(seconds: number): void {
    const element = this.element;
    if (!element) {
      return;
    }
    const nextTime = clampToTrack(seconds, this.getState().duration);
    element.currentTime = nextTime;
    this.setCurrentTime(nextTime);
  }

  /**
   * Writes to the element, whose event updates the state; before it exists, the
   * state.
   */
  private write<K extends 'volume' | 'muted' | 'playbackRate'>(
    key: K,
    value: HTMLAudioElement[K]
  ): void {
    if (this.element) {
      this.element[key] = value;
    } else {
      this.setState({ [key]: value });
    }
  }
}
