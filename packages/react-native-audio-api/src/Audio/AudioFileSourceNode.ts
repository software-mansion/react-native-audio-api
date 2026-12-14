import { AudioEventEmitter, AudioEventSubscription } from '../events';
import type { EventEmptyType } from '../events/types';
import type {
  IAudioFileSourceNode,
  IAudioScheduledSourceNode,
} from '../jsi-interfaces';
import type AudioNode from '../core/AudioNode';
import AudioScheduledSourceNode from '../core/AudioScheduledSourceNode';
import { NotSupportedError, RangeError } from '../errors';

type AttachFileSourceOptions = {
  loop: boolean;
  onEnded: () => void;
};

const MAX_PLAYBACK_RATE = 4;

/** @throws NotSupportedError when `value` is not a rate a file source accepts. */
export function assertValidPlaybackRate(value: number): void {
  if (!Number.isFinite(value) || value < 0 || value > MAX_PLAYBACK_RATE) {
    throw new NotSupportedError(
      `playbackRate must be a non-negative number, less than or equal to ${MAX_PLAYBACK_RATE}.`
    );
  }
}

export class AudioFileSourceNode extends AudioScheduledSourceNode {
  private readonly emitter = new AudioEventEmitter(
    globalThis.__AudioEventEmitter
  );

  private attachedEndedSubscription: AudioEventSubscription | null = null;
  private positionSubscription: AudioEventSubscription | null = null;
  private bufferingSubscription: AudioEventSubscription | null = null;

  /** `null` leaves this source unconnected. */
  private output: AudioNode | null = this.context.destination;
  private isRoutedToOutput = false;

  attach(options: AttachFileSourceOptions): { duration: number } {
    this.resetNodeAndSubscriptions();

    this.attachedEndedSubscription = this.emitter.addAudioEventListener(
      'ended',
      (_event: EventEmptyType) => {
        options.onEnded();
      }
    );
    (this.node as IAudioFileSourceNode).onended =
      this.attachedEndedSubscription.subscriptionId;

    return {
      duration: (this.node as IAudioFileSourceNode).duration,
    };
  }

  dispose(): void {
    this.resetNodeAndSubscriptions();
  }

  /**
   * Routes this source to `output`, the context destination by default.
   *
   * @param output - Node to send this source to, or `null` to leave it
   *   unconnected.
   */
  setOutput(output: AudioNode | null): void {
    this.output = output;

    if (this.isRoutedToOutput) {
      this.disconnectFromOutput();
      this.connectToOutput();
    }
  }

  play(): void {
    this.connectToOutput();
    // copied from audioscheduledsourcenode, so it can bypass requirement of being started only once
    (this.node as IAudioScheduledSourceNode).start(this.context.currentTime);
    this.context.markRunningOnSourceStart();
  }

  pause(): void {
    (this.node as IAudioFileSourceNode).pause();
  }

  seekToTime(seconds: number): void {
    const duration = (this.node as IAudioFileSourceNode).duration;
    const isDurationKnown = duration > 0;
    if (isDurationKnown && !(seconds >= 0 && seconds <= duration)) {
      throw new RangeError(
        `seekToTime must be between 0 and the duration of the audio file (${duration}).`
      );
    }
    if (!isDurationKnown && !(seconds >= 0 && Number.isFinite(seconds))) {
      throw new RangeError(
        'seekToTime must be a finite, non-negative number when the duration of the audio file is unknown.'
      );
    }
    (this.node as IAudioFileSourceNode).seekToTime(seconds);
  }

  setVolume(value: number): void {
    (this.node as IAudioFileSourceNode).volume = value;
  }

  setLoop(value: boolean): void {
    (this.node as IAudioFileSourceNode).loop = value;
  }

  setPlaybackRate(value: number): void {
    assertValidPlaybackRate(value);
    (this.node as IAudioFileSourceNode).playbackRate = value;
  }

  setPreservesPitch(value: boolean): void {
    (this.node as IAudioFileSourceNode).preservesPitch = value;
  }

  getDuration(): number {
    return (this.node as IAudioFileSourceNode).duration;
  }

  getCurrentTime(): number {
    return (this.node as IAudioFileSourceNode).currentTime;
  }

  startPositionTracking(onTime: (seconds: number) => void): void {
    if (!this.node) {
      return;
    }
    this.stopPositionTracking();
    this.positionSubscription = this.emitter.addAudioEventListener(
      'positionChanged',
      (event) => {
        onTime(event.value);
      }
    );
    (this.node as IAudioFileSourceNode).onpositionchanged =
      this.positionSubscription.subscriptionId;
  }

  stopPositionTracking(): void {
    this.positionSubscription?.remove();
    this.positionSubscription = null;

    if (this.node) {
      (this.node as IAudioFileSourceNode).onpositionchanged = '0';
    }
  }

  startBufferingTracking(
    onBufferingChange: (buffering: boolean) => void
  ): void {
    if (!this.node) {
      return;
    }
    this.stopBufferingTracking();
    this.bufferingSubscription = this.emitter.addAudioEventListener(
      'bufferingStateChanged',
      (event) => {
        onBufferingChange(event.value);
      }
    );
    (this.node as IAudioFileSourceNode).onbufferingstatechanged =
      this.bufferingSubscription.subscriptionId;
  }

  stopBufferingTracking(): void {
    this.bufferingSubscription?.remove();
    this.bufferingSubscription = null;

    if (this.node) {
      (this.node as IAudioFileSourceNode).onbufferingstatechanged = '0';
    }
  }

  private resetNodeAndSubscriptions(): void {
    this.stopPositionTracking();
    this.stopBufferingTracking();
    this.attachedEndedSubscription?.remove();
    this.attachedEndedSubscription = null;

    if (this.node) {
      (this.node as IAudioFileSourceNode).onended = '0';
      this.disconnectFromOutput();
    }
  }

  private connectToOutput(): void {
    if (this.isRoutedToOutput) {
      return;
    }
    if (this.output) {
      this.connect(this.output);
    }
    this.isRoutedToOutput = true;
  }

  private disconnectFromOutput(): void {
    this.node.disconnect();
    this.isRoutedToOutput = false;
  }
}
