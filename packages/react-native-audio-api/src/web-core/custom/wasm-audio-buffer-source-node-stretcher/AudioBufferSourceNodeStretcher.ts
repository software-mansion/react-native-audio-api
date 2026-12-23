import { InvalidStateError, RangeError } from '../../../errors';

import AudioParam from '../../param/AudioParam.web';
import AudioBuffer from '../../audiodata/AudioBuffer.web';
import type BaseAudioContext from '../../BaseAudioContext.web';
import AudioNode from '../../AudioNode.web';

import { clamp } from '../../../utils';
import { AudioBufferSourceOptions } from '../../../types';
import LoadCustomWasm, { globalTag } from './LoadCustomWasm';

import { AudioBufferSourceNodeBackend } from '../../types.web';
import {
  ScheduleOptions,
  WasmAudioBufferSourceStretcherNode,
  WasmAudioBufferSourceStretcherNodeFactory,
} from './types';
import AudioStretcherParam, {
  StretcherAutomationEvent,
} from './AudioStretcherParam';

function buildScheduleOptions(
  options: Omit<ScheduleOptions, 'output'>,
  time?: number
): ScheduleOptions {
  if (time === undefined) {
    return options;
  }

  return { ...options, output: time };
}

function detuneCentsToSemitones(cents: number): number {
  return clamp(cents / 100, -12, 12);
}

type PendingParamEvent = {
  param: AudioStretcherParam;
  event: StretcherAutomationEvent;
  mapOptions: (value: number) => Omit<ScheduleOptions, 'output'>;
};

/**
 * Like a browser source node, a started source stays alive until it fires
 * `ended`.
 */
const startedSources = new Set<AudioBufferSourceNodeStretcher>();

/** Retires the processor of a source that was dropped without ever playing. */
const abandonedSources =
  new FinalizationRegistry<WasmAudioBufferSourceStretcherNode>((node) =>
    node.abandon()
  );

export default class AudioBufferSourceNodeStretcher implements AudioBufferSourceNodeBackend {
  private stretcherPromise: Promise<WasmAudioBufferSourceStretcherNode> | null =
    null;

  private node: WasmAudioBufferSourceStretcherNode | null = null;
  private hasBeenStarted: boolean = false;
  private context: BaseAudioContext;
  readonly detune: AudioStretcherParam;
  readonly playbackRate: AudioStretcherParam;

  private _onended: ((event: Event) => void) | null = null;

  private _loop: boolean = false;
  private _loopStart: number = 0;
  private _loopEnd: number = 0;
  private _loopSkip: boolean = false;
  private _onloopended: ((event: object) => void) | undefined = undefined;

  private _buffer: AudioBuffer | null = null;
  private bufferHasBeenSet: boolean = false;
  private _operationChain: Promise<void> = Promise.resolve();
  private _pendingParamEvents: PendingParamEvent[] = [];

  constructor(context: BaseAudioContext, options: AudioBufferSourceOptions) {
    this.context = context;
    // The worklet is loaded as a static asset (served next to the app) rather
    // than bundled, so it is never transformed by the consumer's bundler. The
    // consumer preloads it via LoadCustomWasm(prefix); this call is idempotent.
    const stretcherPromise = (async () => {
      await LoadCustomWasm('/react-native-audio-api');
      const factory = (
        window as unknown as Record<
          string,
          WasmAudioBufferSourceStretcherNodeFactory
        >
      )[globalTag];
      return factory(context.context);
    })();
    this.stretcherPromise = stretcherPromise;
    stretcherPromise.then(
      (node) => {
        this.node = node;
        node.setOneShot();
        AudioBufferSourceNodeStretcher.forwardEnded(node, new WeakRef(this));
        abandonedSources.register(this, node);
      },
      (error: unknown) => console.error(error)
    );

    this.detune = new AudioStretcherParam(
      context,
      options.detune ?? 0,
      0,
      -1200,
      1200,
      (event) => {
        this.handleParamEvent(this.detune, event, (value) => ({
          semitones: detuneCentsToSemitones(value),
        }));
      },
      (cancelTime) => {
        this.cancelStretcherAutomation(cancelTime);
      }
    );
    this.playbackRate = new AudioStretcherParam(
      context,
      options.playbackRate ?? 1,
      1,
      0,
      Infinity,
      (event) => {
        this.handleParamEvent(this.playbackRate, event, (value) => ({
          rate: value,
        }));
      },
      (cancelTime) => {
        this.cancelStretcherAutomation(cancelTime);
      }
    );
    this.buffer = (options.buffer as AudioBuffer) ?? null;
    this._loop = options.loop ?? false;
    this._loopStart = options.loopStart ?? 0;
    this._loopEnd = options.loopEnd ?? 0;
  }

  private static forwardEnded(
    node: WasmAudioBufferSourceStretcherNode,
    owner: WeakRef<AudioBufferSourceNodeStretcher>
  ): void {
    node.addEventListener('ended', (event) => {
      const source = owner.deref();
      if (source) {
        startedSources.delete(source);
        source._onended?.(event);
      }
    });
  }

  private runOnStretcher(
    action: (node: WasmAudioBufferSourceStretcherNode) => void
  ): Promise<void> {
    // A failed load is reported once by the constructor; queued operations skip.
    // No `ended` listener exists without a stretcher, so release the source here.
    this._operationChain = this._operationChain.then(() =>
      this.stretcherPromise!.then(action, () => {
        startedSources.delete(this);
      })
    );
    return this._operationChain;
  }

  private scheduleStretcher(
    options: Omit<ScheduleOptions, 'output'>,
    time?: number
  ): void {
    const scheduleOptions = buildScheduleOptions(options, time);
    this.runOnStretcher((node) => {
      node.schedule(scheduleOptions);
    });
  }

  private cancelStretcherAutomation(cancelTime: number): void {
    this._pendingParamEvents = this._pendingParamEvents.filter(
      (pending) => pending.event.time < cancelTime
    );
    this.runOnStretcher((node) => {
      node.cancelScheduledValues(cancelTime);
    });
  }

  private handleParamEvent(
    param: AudioStretcherParam,
    event: StretcherAutomationEvent,
    mapOptions: (value: number) => Omit<ScheduleOptions, 'output'>
  ): void {
    if (!this.hasBeenStarted) {
      this._pendingParamEvents.push({
        param,
        event,
        mapOptions,
      });
      return;
    }

    this.applyParamEvent(param, event, mapOptions);
  }

  private applyParamEvent(
    param: AudioStretcherParam,
    event: StretcherAutomationEvent,
    mapOptions: (value: number) => Omit<ScheduleOptions, 'output'>
  ): void {
    const samples = param.sampleAutomation(event, (value) => value);
    for (const sample of samples) {
      this.scheduleStretcher(mapOptions(sample.value), sample.time);
    }
  }

  private flushPendingParamEvents(): void {
    const pending = this._pendingParamEvents;
    this._pendingParamEvents = [];
    for (const { param, event, mapOptions } of pending) {
      this.applyParamEvent(param, event, mapOptions);
    }
  }

  connect(destination: AudioNode | AudioParam): AudioNode | AudioParam {
    const action = (node: WasmAudioBufferSourceStretcherNode) => {
      if (destination instanceof AudioParam) {
        node.connect(destination.param);
        return;
      }
      node.connect(destination.node);
    };

    this.runOnStretcher(action);
    return destination;
  }

  disconnect(destination?: AudioNode | AudioParam): void {
    const action = (node: WasmAudioBufferSourceStretcherNode) => {
      if (destination === undefined) {
        node.disconnect();
        return;
      }

      if (destination instanceof AudioParam) {
        node.disconnect(destination.param);
        return;
      }
      node.disconnect(destination.node);
    };

    this.runOnStretcher(action);
  }

  start(when?: number, offset?: number, duration?: number): void {
    if (when && when < 0) {
      throw new RangeError(
        `when must be a finite non-negative number: ${when}`
      );
    }

    if (offset && offset < 0) {
      throw new RangeError(
        `offset must be a finite non-negative number: ${offset}`
      );
    }

    if (duration && duration < 0) {
      throw new RangeError(
        `duration must be a finite non-negative number: ${duration}`
      );
    }

    if (this.hasBeenStarted) {
      throw new InvalidStateError('Cannot call start more than once');
    }

    this.hasBeenStarted = true;
    startedSources.add(this);
    const startAt =
      !when || when < this.context.currentTime
        ? this.context.currentTime
        : when;

    this.runOnStretcher((node) => {
      const playbackRate = this.playbackRate.getValueAtTime(startAt);
      const detune = this.detune.getValueAtTime(startAt);
      node.start(
        startAt,
        offset,
        duration,
        playbackRate,
        detuneCentsToSemitones(detune)
      );

      // Pin the loop to the same segment start() just scheduled (output=startAt).
      // A separate schedule() with no output would land at the worklet's own
      // (later) currentTime as an inactive trailing segment and silence playback.
      if (this.loop) {
        node.schedule({ output: startAt, ...this.getLoopBounds() });
      }

      this.flushPendingParamEvents();
    });
  }

  stop(when?: number): void {
    if (when !== undefined && when < 0) {
      throw new RangeError(
        `when must be a finite non-negative number: ${when}`
      );
    }
    // Passing `undefined` lets the worklet stop at its own fresh currentTime.
    // Passing 0 would schedule deactivation before the start segment (a no-op).
    this.runOnStretcher((node) => {
      node.stop(when);
    });
  }

  get buffer(): AudioBuffer | null {
    return this._buffer;
  }

  set buffer(buffer: AudioBuffer | null) {
    if (buffer !== null && this.bufferHasBeenSet) {
      throw new InvalidStateError(
        'The buffer can only be set once and cannot be changed afterwards.'
      );
    }

    this._buffer = buffer;
    if (buffer !== null) {
      this.bufferHasBeenSet = true;
    }

    this.runOnStretcher((node) => {
      node.dropBuffers();

      if (!buffer) {
        return;
      }

      const channelArrays: Float32Array[] = [];

      for (let i = 0; i < buffer.numberOfChannels; i++) {
        channelArrays.push(buffer.getChannelData(i));
      }

      node.addBuffers(channelArrays);
    });
  }

  // As in AudioBufferSourceNode, loop points that don't form a range (the
  // 0/0 default included) mean the whole buffer is looped.
  private getLoopBounds(): { loopStart: number; loopEnd: number } {
    if (this._loopStart >= 0 && this._loopStart < this._loopEnd) {
      return { loopStart: this._loopStart, loopEnd: this._loopEnd };
    }
    return { loopStart: 0, loopEnd: this._buffer?.duration ?? 0 };
  }

  // Unlike the browser AudioBufferSourceNode, the WASM worklet only picks up
  // loop bounds when they are scheduled. start() schedules the initial loop;
  // these setters must re-schedule so live changes take effect while playing.
  private applyLoopToStretcher(): void {
    if (!this.hasBeenStarted) {
      return;
    }
    this.runOnStretcher((node) => {
      if (this._loop) {
        node.schedule(this.getLoopBounds());
      } else {
        // Zero-length loop disables looping in the worklet going forward.
        node.schedule({ loopStart: 0, loopEnd: 0 });
      }
    });
  }

  get loop(): boolean {
    return this._loop;
  }

  set loop(value: boolean) {
    this._loop = value;
    this.applyLoopToStretcher();
  }

  get loopStart(): number {
    return this._loopStart;
  }

  set loopStart(value: number) {
    this._loopStart = value;
    this.applyLoopToStretcher();
  }

  get loopEnd(): number {
    return this._loopEnd;
  }

  set loopEnd(value: number) {
    this._loopEnd = value;
    this.applyLoopToStretcher();
  }

  get loopSkip(): boolean {
    return this._loopSkip;
  }

  set loopSkip(value: boolean) {
    this._loopSkip = value;
  }

  get onloopended(): ((event: object) => void) | undefined {
    return this._onloopended;
  }

  // The WASM stretcher has no per-loop event; callback is stored but never fired.
  set onloopended(callback: ((event: object) => void) | null) {
    this._onloopended = callback ?? undefined;
  }

  get onended(): ((event: Event) => void) | null {
    return this._onended;
  }

  set onended(callback: ((event: Event) => void) | null) {
    this._onended = callback;
  }
}
