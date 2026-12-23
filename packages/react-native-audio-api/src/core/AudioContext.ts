import { assertSupportedSampleRate } from '../utils/validation';
import { AudioEventEmitter } from '../events';
import { IAudioContext } from '../jsi-interfaces';
import AudioManager from '../system';
import { AudioContextOptions, AudioTimestamp } from '../types';
import type { AudioTagHandle } from './AudioTagHandle';
import BaseAudioContext from './BaseAudioContext';
import MediaElementAudioSourceNode from './sources/MediaElementAudioSourceNode';

export default class AudioContext extends BaseAudioContext<IAudioContext> {
  public onerror: (() => void) | null = null;

  /** Spec: `[[suspended by user]]`. Keeps a source start from resuming. */
  private suspendedByUser = false;

  private readonly errorSubscription: ReturnType<
    AudioEventEmitter['addAudioEventListener']
  >;

  constructor(options?: AudioContextOptions) {
    if (options?.sampleRate != null) {
      assertSupportedSampleRate(options.sampleRate);
    }

    super(
      globalThis.__createAudioContext(
        options?.sampleRate || AudioManager.getDevicePreferredSampleRate(),
        options?.latencyHint,
        options?.androidOutputProfile
      )
    );

    this.errorSubscription = this.audioEventEmitter.addAudioEventListener(
      'contextError',
      () => {
        try {
          this.onerror?.();
        } finally {
          // Spec: after the `error` event, only when running. Keeps
          // `suspendedByUser`: a pending suspend() set it.
          if (this.publishedState === 'running') {
            this.publishedState = 'suspended';
          }
        }
      }
    );
    this.context.onerror = this.errorSubscription.subscriptionId;
  }

  public get baseLatency(): number {
    return this.context.baseLatency;
  }

  public get outputLatency(): number {
    return this.context.outputLatency;
  }

  /**
   * The context time of the sample leaving the output device now, and now on
   * the `performance.now()` clock. Both are `0` until the context has rendered
   * its first block.
   */
  getOutputTimestamp(): AudioTimestamp {
    return this.context.getOutputTimestamp();
  }

  async close(): Promise<undefined> {
    await this.transitionTo('closed', this.context.close());
    this.errorSubscription.remove();
    return undefined;
  }

  async resume(): Promise<undefined> {
    this.suspendedByUser = false;
    try {
      return await this.transitionTo('running', this.context.resume());
    } catch (error) {
      // Failing to restart a lost stream suspends a running context.
      if (this.publishedState === 'running') {
        this.publishedState = 'suspended';
      }
      throw error;
    }
  }

  async suspend(): Promise<undefined> {
    this.suspendedByUser = true;
    return this.transitionTo('suspended', this.context.suspend());
  }

  /**
   * @internal Called by AudioScheduledSourceNode.start(). The native driver
   * can start implicitly from the first scheduled source, with no promise to
   * carry the transition, so this issues the resume whose resolution publishes
   * it. Asks the engine: `state` lags behind it, also inside `onerror`.
   */
  public override markRunningOnSourceStart(): void {
    if (!this.suspendedByUser && this.context.state === 'suspended') {
      this.resume().catch(() => {
        // Nothing awaits this transition: start() carries no promise for it.
      });
    }
  }

  createMediaElementSource(
    mediaElement: AudioTagHandle
  ): MediaElementAudioSourceNode {
    return new MediaElementAudioSourceNode(this, { mediaElement });
  }
}
