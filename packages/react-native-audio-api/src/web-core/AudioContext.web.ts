import { assertSupportedSampleRate } from '../utils/validation';
import { AudioContextOptions, AudioTimestamp } from '../types';
import BaseAudioContext from './BaseAudioContext.web';
import { loadEngine, releaseSources } from './engine';
import MediaElementAudioSourceNode from './sources/MediaElementAudioSourceNode.web';

export default class AudioContext extends BaseAudioContext<globalThis.AudioContext> {
  public onerror: (() => void) | null = null;

  constructor(options?: AudioContextOptions) {
    if (options?.sampleRate != null) {
      assertSupportedSampleRate(options.sampleRate);
    }

    super(
      new window.AudioContext({
        sampleRate: options?.sampleRate,
        latencyHint: options?.latencyHint,
      })
    );

    this.context.addEventListener('error', () => this.onerror?.());
    // Early, because a source started before it has loaded starts late. The sources report a failure.
    loadEngine(this.context);
  }

  public get baseLatency(): number {
    return this.context.baseLatency;
  }

  public get outputLatency(): number {
    return this.context.outputLatency;
  }

  getOutputTimestamp(): AudioTimestamp {
    const { contextTime = 0, performanceTime = 0 } =
      this.context.getOutputTimestamp();
    return { contextTime, performanceTime };
  }

  createMediaElementSource(
    mediaElement: HTMLMediaElement
  ): MediaElementAudioSourceNode {
    return new MediaElementAudioSourceNode(
      this,
      this.context.createMediaElementSource(mediaElement),
      mediaElement
    );
  }

  async close(): Promise<void> {
    await this.context.close();
    releaseSources(this.context, true);
  }

  async resume(): Promise<void> {
    await Promise.all([
      this.context.resume(),
      // So that sources started from now on are on time. All other nodes work without it.
      loadEngine(this.context).catch(() => {}),
    ]);
  }

  async suspend(): Promise<void> {
    await this.context.suspend();
  }
}
