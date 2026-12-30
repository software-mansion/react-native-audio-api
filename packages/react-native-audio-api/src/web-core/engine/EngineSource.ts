import type { EventEmptyType, EventTypeWithValue } from '../../events/types';
import type { AudioBufferSourceOptions } from '../../types';
import {
  assertEngineSupported,
  isEngineReady,
  keepAlive,
  letGo,
  loadEngine,
  trackDelivery,
} from '.';
import { PROCESSOR_NAME } from './bufferSourceProcessor';
import type {
  MessageFromProcessor,
  MessageToProcessor,
  SourceOptions,
  SourceState,
} from './bufferSourceProcessor';

/**
 * Up to this many frames, about 5 s, the samples come along when the source is
 * created, so it can play in the very next block. The audio thread copies them
 * then, which would hold it up for a long buffer: that one is handed over in a
 * message of its own, without a copy.
 */
const MAX_SHORT_LENGTH = 2 ** 18;

/** `Wsola::MAX_PLAYBACK_RATE` in C++. */
const MAX_STRETCH_RATE = 4;

/**
 * Plays a buffer with the native engine, compiled to WebAssembly: what the host
 * object is on native. It checks no arguments, that is up to its owner.
 *
 * The worklet node can only be created once its module has loaded and the
 * buffer is known. What has to be there from the beginning are browser nodes: a
 * gain at the output, and a constant source for each AudioParam.
 */
export default class EngineSource {
  /**
   * What an app sees as the node. It has the attributes and the events of a
   * source, but never plays: connecting it connects `output`.
   */
  readonly node: globalThis.ConstantSourceNode;
  readonly state: Readonly<SourceState>;

  onloopended: ((event: EventEmptyType) => void) | null = null;
  onpositionchanged: ((event: EventTypeWithValue) => void) | null = null;

  private readonly output: globalThis.GainNode;
  private readonly playbackRateSource: globalThis.ConstantSourceNode;
  private readonly detuneSource: globalThis.ConstantSourceNode;
  private readonly pitchCorrection: boolean;
  private buffer: globalThis.AudioBuffer | null = null;
  private startArguments: Pick<
    SourceOptions,
    'when' | 'offset' | 'duration'
  > | null = null;

  private worklet: AudioWorkletNode | null = null;
  private hasEnded = false;
  /** Waiting for the audio thread to confirm what it was sent, in order. */
  private readonly arrivals: (() => void)[] = [];

  constructor(
    private readonly context: globalThis.BaseAudioContext,
    options: AudioBufferSourceOptions
  ) {
    assertEngineSupported(context);
    this.node = new globalThis.ConstantSourceNode(context);
    this.output = new globalThis.GainNode(context);
    Object.assign(this.node, {
      connect: this.output.connect.bind(this.output),
      disconnect: this.output.disconnect.bind(this.output),
    });
    this.playbackRateSource = new globalThis.ConstantSourceNode(context, {
      offset: options.playbackRate ?? 1,
    });
    this.detuneSource = new globalThis.ConstantSourceNode(context, {
      offset: options.detune ?? 0,
    });
    this.pitchCorrection = options.pitchCorrection ?? false;
    // An offset has other defaults and limits. They are read-only, so they
    // can't just be assigned.
    Object.defineProperty(this.detune, 'defaultValue', { value: 0 });
    if (this.pitchCorrection) {
      Object.defineProperties(this.playbackRate, {
        minValue: { value: 0 },
        maxValue: { value: MAX_STRETCH_RATE },
      });
    }
    this.state = {
      stopTime: Infinity,
      loop: options.loop ?? false,
      loopStart: options.loopStart ?? 0,
      loopEnd: options.loopEnd ?? 0,
      positionInterval: 0,
    };
    loadEngine(context).then(
      () => this.createWorklet(),
      (error: unknown) => console.error(error)
    );
  }

  get playbackRate(): globalThis.AudioParam {
    return this.playbackRateSource.offset;
  }

  get detune(): globalThis.AudioParam {
    return this.detuneSource.offset;
  }

  start(when: number, offset: number, duration: number = -1): void {
    this.startArguments = { when, offset, duration };
    keepAlive(this.context, this);
    this.playbackRateSource.start();
    this.detuneSource.start();
    if (this.buffer) {
      this.createWorklet();
    } else {
      this.endUnlessBufferComes();
    }
  }

  stop(when: number): void {
    this.update({ stopTime: Math.max(when, this.context.currentTime) });
  }

  setBuffer(buffer: globalThis.AudioBuffer | null): void {
    this.buffer = buffer;
    if (buffer) {
      this.createWorklet();
    } else if (this.worklet) {
      // As on native, a source that loses its buffer has nothing left to play.
      this.stop(0);
    } else if (this.startArguments) {
      this.endUnlessBufferComes();
    }
  }

  update(change: Partial<SourceState>): void {
    Object.assign(this.state, change);
    if (this.worklet) {
      this.send({ state: this.state });
      this.expectArrival();
    }
  }

  /**
   * Lets go of the audio thread. A port that stays open is never collected.
   *
   * @param isAudioThreadGone - Otherwise it is asked, so that what it still has
   *   to say arrives first.
   */
  release(isAudioThreadGone: boolean): void {
    if (isAudioThreadGone) {
      this.worklet?.port.close();
    } else {
      this.send('release');
    }
  }

  /**
   * As on native, a source that has no buffer ends with the next block that is
   * rendered, whatever its start time. The `ended` event of a silent source
   * tells when that was.
   */
  private endUnlessBufferComes(): void {
    const probe = new globalThis.ConstantSourceNode(this.context, {
      offset: 0,
    });
    probe.onended = () => {
      if (!this.buffer && !this.hasEnded) {
        this.end();
      }
    };
    probe.connect(this.context.destination);
    probe.start();
    probe.stop();
  }

  /** Does nothing until there is a module, a buffer and a start time. */
  private createWorklet(): void {
    const { context, buffer, startArguments } = this;
    if (
      this.worklet ||
      this.hasEnded ||
      !buffer ||
      !startArguments ||
      !isEngineReady(context) ||
      // It would never play, and nobody would release it.
      context.state === 'closed'
    ) {
      return;
    }

    const { numberOfChannels, length } = buffer;
    const isShort = length <= MAX_SHORT_LENGTH;
    // Copies, because sending them takes them away from this side.
    const samples = Array.from({ length: numberOfChannels }, (_, channel) =>
      buffer.getChannelData(channel).slice()
    );
    const processorOptions: SourceOptions = {
      ...startArguments,
      ...this.state,
      numberOfChannels,
      length,
      bufferSampleRate: buffer.sampleRate,
      pitchCorrection: this.pitchCorrection,
      samples: isShort ? samples : null,
    };
    const worklet = new globalThis.AudioWorkletNode(context, PROCESSOR_NAME, {
      numberOfInputs: 0,
      outputChannelCount: [numberOfChannels],
      processorOptions,
    });
    worklet.port.onmessage = ({ data }: MessageEvent<MessageFromProcessor>) =>
      this.receive(data);
    this.playbackRateSource.connect(worklet.parameters.get('playbackRate')!);
    this.detuneSource.connect(worklet.parameters.get('detune')!);
    worklet.connect(this.output);
    this.worklet = worklet;

    if (!isShort) {
      this.send(
        { samples },
        samples.map((channel) => channel.buffer)
      );
    }
    this.expectArrival();
  }

  private send(message: MessageToProcessor, transfer: Transferable[] = []) {
    this.worklet?.port.postMessage(message, transfer);
  }

  private receive(message: MessageFromProcessor): void {
    if (message === 'arrived') {
      this.arrivals.shift()?.();
    } else if (message === 'released') {
      this.worklet?.port.close();
    } else if (message === 'ended') {
      this.end();
    } else if (message === 'loopended') {
      this.onloopended?.({});
    } else {
      this.onpositionchanged?.({ value: message.position });
    }
  }

  private expectArrival(): void {
    trackDelivery(
      this.context,
      new Promise((resolve) => this.arrivals.push(resolve))
    );
  }

  private end(): void {
    this.playbackRateSource.stop();
    this.detuneSource.stop();
    letGo(this.context, this);
    this.hasEnded = true;
    // It stays connected: this can come while its last block is still being mixed.
    this.worklet?.port.close();
    this.worklet = null;
    this.arrivals.splice(0).forEach((arrived) => arrived());
    this.node.dispatchEvent(new Event('ended'));
  }
}
