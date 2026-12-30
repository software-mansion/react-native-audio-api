import { IAudioScheduledSourceNode } from '../../jsi-interfaces';
import AudioNode from '../AudioNode';
import { assertCanStart, assertCanStop } from '../../utils/validation';
import { EventEmptyType } from '../../events/types';
import { AudioEventEmitter, AudioEventSubscription } from '../../events';

export default class AudioScheduledSourceNode extends AudioNode {
  protected hasBeenStarted: boolean = false;
  protected readonly audioEventEmitter = new AudioEventEmitter(
    globalThis.__AudioEventEmitter
  );

  private onendedCallback?: (event: EventEmptyType) => void;
  private endedListeners = new Set<(event: EventEmptyType) => void>();
  private endedSubscription: AudioEventSubscription | null = null;

  public start(when: number = 0): void {
    assertCanStart(this.hasBeenStarted, when);

    this.hasBeenStarted = true;
    (this.node as IAudioScheduledSourceNode).start(when);
    this.context.markRunningOnSourceStart();
  }

  public stop(when: number = 0): void {
    assertCanStop(this.hasBeenStarted, when);

    (this.node as IAudioScheduledSourceNode).stop(when);
  }

  public get onended(): ((event: EventEmptyType) => void) | undefined {
    return this.onendedCallback;
  }

  public set onended(callback: ((event: EventEmptyType) => void) | null) {
    this.onendedCallback = callback ?? undefined;
    this.syncEndedSubscription();
  }

  /**
   * @internal Exists only for the WPT harness (audiosource-onended.html registers
   * `ended` this way); apps use `onended`. Shares
   * one native subscription with `onended`; event types other than `ended` are
   * ignored.
   */
  public addEventListener(
    type: string,
    listener: (event: EventEmptyType) => void
  ): void {
    if (type !== 'ended') {
      return;
    }

    this.endedListeners.add(listener);
    this.syncEndedSubscription();
  }

  /** @internal Counterpart of `addEventListener`, for the WPT harness. */
  public removeEventListener(
    type: string,
    listener: (event: EventEmptyType) => void
  ): void {
    if (type !== 'ended') {
      return;
    }

    this.endedListeners.delete(listener);
    this.syncEndedSubscription();
  }

  /**
   * Keep exactly one native `ended` subscription alive while any consumer
   * (handler or listener) exists, and none otherwise — an orphaned subscription
   * would retain this node in the native event loop.
   */
  private syncEndedSubscription(): void {
    this.endedSubscription?.remove();
    this.endedSubscription = null;

    if (!this.onendedCallback && this.endedListeners.size === 0) {
      (this.node as IAudioScheduledSourceNode).onended = '0';
      return;
    }

    this.endedSubscription = this.audioEventEmitter.addAudioEventListener(
      'ended',
      (event: EventEmptyType) => this.dispatchEnded(event)
    );
    (this.node as IAudioScheduledSourceNode).onended =
      this.endedSubscription.subscriptionId;
  }

  private dispatchEnded(event: EventEmptyType): void {
    const endedEvent = { ...event, type: 'ended', target: this };
    this.onendedCallback?.(endedEvent);
    this.endedListeners.forEach((listener) => listener(endedEvent));
  }
}
