import { InvalidStateError, NotSupportedError } from '../errors';
import { AudioEventEmitter } from '../events';
import { IBaseAudioContext } from '../jsi-interfaces';
import {
  ContextState,
  DecodeDataInput,
  AudioBufferQueueSourceOptions,
  PannerOptions,
} from '../types';
import AnalyserNode from './analysis/AnalyserNode';
import AudioBuffer from '../audiodata/AudioBuffer';
import AudioBufferQueueSourceNode from './sources/AudioBufferQueueSourceNode';
import AudioBufferSourceNode from './sources/AudioBufferSourceNode';
import { decodeAudioData, decodePCMInBase64 } from '../decoding/AudioDecoder';
import AudioDestinationNode from './destinations/AudioDestinationNode';
import AudioListener from './AudioListener';
import BiquadFilterNode from './effects/BiquadFilterNode';
import ChannelMergerNode from './effects/channel_merger/ChannelMergerNode';
import ChannelSplitterNode from './effects/channel_splitter/ChannelSplitterNode';
import ConstantSourceNode from './sources/ConstantSourceNode';
import ConvolverNode from './effects/ConvolverNode';
import DelayNode from './effects/DelayNode';
import GainNode from './effects/GainNode';
import IIRFilterNode from './effects/IIRFilterNode';
import OscillatorNode from './sources/OscillatorNode';
import PeriodicWave from './effects/PeriodicWave';
import StereoPannerNode from './effects/StereoPannerNode';
import PannerNode from './effects/PannerNode';
import WaveShaperNode from './effects/WaveShaperNode';

export default class BaseAudioContext<
  TContext extends IBaseAudioContext = IBaseAudioContext,
> {
  readonly destination: AudioDestinationNode;
  readonly listener: AudioListener;
  readonly sampleRate: number;
  /** @internal */
  readonly context: TContext;

  constructor(context: TContext) {
    this.context = context;
    this.destination = new AudioDestinationNode(this, context.destination);
    this.listener = new AudioListener(this, context.listener);
    this.sampleRate = context.sampleRate;

    this.stateChangeSubscription = this.audioEventEmitter.addAudioEventListener(
      'stateChange',
      (event) => {
        try {
          this.onstatechange?.();
        } finally {
          if (event?.state === 'closed') {
            this.releaseStateChangeSubscription();
          }
        }
      }
    );
    this.context.onstatechange = this.stateChangeSubscription.subscriptionId;
  }

  /**
   * Backs `state`. Unlike the native context's own `state`, it changes only
   * together with what the app is told: a settled promise or an event.
   */
  protected publishedState: ContextState = 'suspended';

  protected readonly audioEventEmitter = new AudioEventEmitter(
    globalThis.__AudioEventEmitter
  );

  private stateChangeSubscription: ReturnType<
    AudioEventEmitter['addAudioEventListener']
  > | null;

  /**
   * The native event loop is process-global and keeps this listener (and,
   * through its closure, the whole context) alive until it is removed, so the
   * subscription is released once the terminal `closed` statechange has been
   * delivered. Removing it right after `close()` resolves would drop that
   * event: the native side resolves the promise before dispatching it.
   */
  private releaseStateChangeSubscription(): void {
    const subscription = this.stateChangeSubscription;
    if (subscription == null) {
      return;
    }
    this.stateChangeSubscription = null;
    this.context.onstatechange = '0';
    subscription.remove();
  }

  public onstatechange: (() => void) | null = null;

  public get currentTime(): number {
    return this.context.currentTime;
  }

  public get state(): ContextState {
    return this.publishedState;
  }

  /** Publishes `nextState` once the native call has been accepted. */
  protected async transitionTo(
    nextState: ContextState,
    nativeCall: Promise<undefined>
  ): Promise<undefined> {
    try {
      await nativeCall;
    } catch (error) {
      throw new InvalidStateError((error as Error).message);
    }
    this.publishedState = nextState;
    return undefined;
  }

  /**
   * @internal Called by AudioScheduledSourceNode.start(). No-op here: only
   * AudioContext overrides it, since only AudioContext's native driver can
   * start implicitly from a source's start() call. OfflineAudioContext only
   * starts rendering from an explicit startRendering() call.
   */
  public markRunningOnSourceStart(): void {}

  public async decodeAudioData(
    input: DecodeDataInput,
    fetchOptions?: RequestInit
  ): Promise<AudioBuffer> {
    return await decodeAudioData(input, this.sampleRate, fetchOptions);
  }

  public async decodePCMInBase64(
    base64String: string,
    inputSampleRate: number,
    inputChannelCount: number,
    isInterleaved: boolean = true
  ): Promise<AudioBuffer> {
    return await decodePCMInBase64(
      base64String,
      inputSampleRate,
      inputChannelCount,
      isInterleaved
    );
  }

  createOscillator(): OscillatorNode {
    return new OscillatorNode(this);
  }

  createConstantSource(): ConstantSourceNode {
    return new ConstantSourceNode(this);
  }

  createGain(): GainNode {
    return new GainNode(this);
  }

  createDelay(maxDelayTime?: number): DelayNode {
    if (maxDelayTime !== undefined) {
      return new DelayNode(this, { maxDelayTime });
    } else {
      return new DelayNode(this);
    }
  }

  createStereoPanner(): StereoPannerNode {
    return new StereoPannerNode(this);
  }

  createPanner(options?: PannerOptions): PannerNode {
    return new PannerNode(this, options);
  }

  createBiquadFilter(): BiquadFilterNode {
    return new BiquadFilterNode(this);
  }

  createBufferSource(options?: {
    pitchCorrection: boolean;
  }): AudioBufferSourceNode {
    if (options !== undefined) {
      return new AudioBufferSourceNode(this, options);
    } else {
      return new AudioBufferSourceNode(this);
    }
  }

  createIIRFilter(feedforward: number[], feedback: number[]): IIRFilterNode {
    if (feedforward.length < 1 || feedforward.length > 20) {
      throw new NotSupportedError(
        `The provided feedforward array has length (${feedforward.length}) outside the range [1, 20]`
      );
    }
    if (feedback.length < 1 || feedback.length > 20) {
      throw new NotSupportedError(
        `The provided feedback array has length (${feedback.length}) outside the range [1, 20]`
      );
    }

    if (feedforward.every((value) => value === 0)) {
      throw new InvalidStateError(
        `Feedforward array must contain at least one non-zero value`
      );
    }

    if (feedback[0] === 0) {
      throw new InvalidStateError(
        `First value of feedback array cannot be zero`
      );
    }

    return new IIRFilterNode(this, { feedforward, feedback });
  }

  createBufferQueueSource(
    options?: AudioBufferQueueSourceOptions
  ): AudioBufferQueueSourceNode {
    if (options !== undefined) {
      return new AudioBufferQueueSourceNode(this, options);
    } else {
      return new AudioBufferQueueSourceNode(this);
    }
  }

  createBuffer(
    numberOfChannels: number,
    length: number,
    sampleRate: number
  ): AudioBuffer {
    return new AudioBuffer({ numberOfChannels, length, sampleRate });
  }

  createPeriodicWave(
    real: Float32Array,
    imag: Float32Array,
    constraints?: PeriodicWaveConstraints
  ): PeriodicWave {
    return new PeriodicWave(this, { real, imag, ...constraints });
  }

  createAnalyser(): AnalyserNode {
    return new AnalyserNode(this);
  }

  createConvolver(): ConvolverNode {
    return new ConvolverNode(this);
  }

  createWaveShaper(): WaveShaperNode {
    return new WaveShaperNode(this);
  }

  createChannelMerger(numberOfInputs?: number): ChannelMergerNode {
    return new ChannelMergerNode(
      this,
      numberOfInputs !== undefined ? { numberOfInputs } : undefined
    );
  }

  createChannelSplitter(numberOfOutputs?: number): ChannelSplitterNode {
    return new ChannelSplitterNode(
      this,
      numberOfOutputs !== undefined ? { numberOfOutputs } : undefined
    );
  }
}
