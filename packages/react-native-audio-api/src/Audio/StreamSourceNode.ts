import { AudioEventEmitter, AudioEventSubscription } from '../events';
import type { IStreamSourceNode } from '../jsi-interfaces';
import type AudioNode from '../core/AudioNode';
import AudioScheduledSourceNode from '../core/sources/AudioScheduledSourceNode';
import { NotSupportedError } from '../errors';

const MAX_PLAYBACK_RATE = 4;

/** @throws NotSupportedError when `value` is not a rate a stream source accepts. */
export function assertValidPlaybackRate(value: number): void {
  if (!Number.isFinite(value) || value < 0 || value > MAX_PLAYBACK_RATE) {
    throw new NotSupportedError(
      `playbackRate must be a non-negative number, less than or equal to ${MAX_PLAYBACK_RATE}.`
    );
  }
}

export class StreamSourceNode extends AudioScheduledSourceNode {
  private readonly emitter = new AudioEventEmitter(
    globalThis.__AudioEventEmitter
  );

  private attachedEndedSubscription: AudioEventSubscription | null = null;
  private positionSubscription: AudioEventSubscription | null = null;
  private bufferingSubscription: AudioEventSubscription | null = null;

  /** `null` leaves this source unconnected. */
  private output: AudioNode | null = this.context.destination;
  private isRoutedToOutput = false;

  private get stream(): IStreamSourceNode {
    return this.node as IStreamSourceNode;
  }

  /** Called once, right after construction. */
  attach(onEnded: () => void): void {
    this.attachedEndedSubscription = this.emitter.addAudioEventListener(
      'ended',
      () => onEnded()
    );
    this.stream.onended = this.attachedEndedSubscription.subscriptionId;
  }

  dispose(): void {
    this.stopPositionTracking();
    this.stopBufferingTracking();
    this.attachedEndedSubscription?.remove();
    this.attachedEndedSubscription = null;
    this.stream.onended = '0';
    this.disconnectFromOutput();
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
    this.stream.start(this.context.currentTime);
    this.context.markRunningOnSourceStart();
  }

  pause(): void {
    this.stream.pause();
  }

  /** @param seconds - Within the track: the tag bounds it with `clampToTrack`. */
  seekToTime(seconds: number): void {
    this.stream.seekToTime(seconds);
  }

  setVolume(value: number): void {
    this.stream.volume = value;
  }

  setLoop(value: boolean): void {
    this.stream.loop = value;
  }

  setPlaybackRate(value: number): void {
    this.stream.playbackRate = value;
  }

  setPreservesPitch(value: boolean): void {
    this.stream.preservesPitch = value;
  }

  getDuration(): number {
    return this.stream.duration;
  }

  startPositionTracking(onTime: (seconds: number) => void): void {
    this.stopPositionTracking();
    this.positionSubscription = this.emitter.addAudioEventListener(
      'positionChanged',
      (event) => {
        onTime(event.value);
      }
    );
    this.stream.onpositionchanged = this.positionSubscription.subscriptionId;
  }

  stopPositionTracking(): void {
    this.positionSubscription?.remove();
    this.positionSubscription = null;

    this.stream.onpositionchanged = '0';
  }

  startBufferingTracking(
    onBufferingChange: (buffering: boolean) => void
  ): void {
    this.stopBufferingTracking();
    this.bufferingSubscription = this.emitter.addAudioEventListener(
      'bufferingStateChanged',
      (event) => {
        onBufferingChange(event.value);
      }
    );
    this.stream.onbufferingstatechanged =
      this.bufferingSubscription.subscriptionId;
  }

  stopBufferingTracking(): void {
    this.bufferingSubscription?.remove();
    this.bufferingSubscription = null;

    this.stream.onbufferingstatechanged = '0';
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
