import type {
  AudioBuffer,
  AudioBufferSourceNode,
  AudioContext,
} from 'react-native-audio-api';

const RENDER_QUANTUM = 128;
/**
 * How far ahead a chain is started and its rate changed, so that the audio
 * thread hears of both in time: a late chunk would overlap the next one.
 */
const CHAIN_DELAY = 8 * RENDER_QUANTUM;
const MIN_CHUNKS_AHEAD = 3;
const MIN_SECONDS_AHEAD = 1;

interface PlayOptions {
  buffer: AudioBuffer;
  /** Seconds per chunk; `Infinity` plays the whole buffer with one source. */
  chunkDuration: number;
  /** Where in the buffer to start, in seconds. */
  position: number;
  playbackRate: number;
  pitchCorrection: boolean;
}

/** Times are in context frames, `content*` and `framesLeft` in buffer frames. */
interface LiveChunk {
  source: AudioBufferSourceNode;
  startFrame: number;
  contentStart: number;
  contentEnd: number;
  /** What is left to play at `anchorFrame`, the start or last rate change. */
  framesLeft: number;
  anchorFrame: number;
}

/**
 * Plays a buffer cut into chunks, each with its own `AudioBufferSourceNode`
 * scheduled for the exact frame the previous one ends on.
 */
export default class ChunkPlayer {
  private options: PlayOptions | null = null;
  private playbackRate = 1;
  private live: LiveChunk[] = [];
  /** The buffer frame and the context frame the next chunk starts from. */
  private nextContent = 0;
  private nextStart = 0;

  constructor(
    private readonly context: AudioContext,
    private readonly onEnded: () => void
  ) {}

  play(options: PlayOptions) {
    this.stop();
    this.options = options;
    this.playbackRate = Math.fround(options.playbackRate);
    this.nextContent = Math.round(options.position * this.context.sampleRate);
    this.nextStart = this.now() + this.delay();
    this.fill();
  }

  stop() {
    this.live.forEach(release);
    this.live = [];
    this.options = null;
  }

  setPlaybackRate(playbackRate: number) {
    if (!this.options) {
      return;
    }

    const changeFrame = this.now() + this.delay();
    // Half a quantum early, so that rounding can't move it to the next quantum.
    const changeTime =
      Math.max(0, changeFrame - RENDER_QUANTUM / 2) / this.context.sampleRate;

    // A start time can't be moved, so the chunks still waiting are replaced.
    const waiting = this.live.filter(
      ({ startFrame }) => startFrame > changeFrame
    );
    waiting.forEach(release);
    this.live = this.live.filter(
      (chunk) =>
        chunk.startFrame <= changeFrame && this.endOf(chunk) > changeFrame
    );

    for (const chunk of this.live) {
      chunk.framesLeft = this.framesLeftAt(chunk, changeFrame);
      chunk.anchorFrame = changeFrame;
      chunk.source.playbackRate.setValueAtTime(playbackRate, changeTime);
    }
    this.playbackRate = Math.fround(playbackRate);

    const last = this.live[this.live.length - 1] as LiveChunk | undefined;
    if (last) {
      this.nextContent = last.contentEnd;
      this.nextStart = this.endOf(last);
    } else if (waiting.length > 0) {
      this.nextContent = waiting[0].contentStart;
      this.nextStart = waiting[0].startFrame;
    }
    this.fill();
  }

  /** The playback position in seconds. */
  getPosition(): number {
    const now = this.now();
    const chunk = this.live.find((candidate) => this.endOf(candidate) > now);
    const content = chunk
      ? chunk.contentEnd - this.framesLeftAt(chunk, now)
      : this.nextContent;
    return content / this.context.sampleRate;
  }

  private now(): number {
    return Math.round(this.context.currentTime * this.context.sampleRate);
  }

  /** A single source has no neighbour to line up with, so it never waits. */
  private delay(): number {
    return this.options?.chunkDuration === Infinity ? 0 : CHAIN_DELAY;
  }

  private framesLeftAt(chunk: LiveChunk, frame: number): number {
    const framesPlayed = Math.max(0, frame - chunk.anchorFrame);
    return chunk.framesLeft - framesPlayed * this.playbackRate;
  }

  /** Rounded like the engine rounds it, or the seams would be a frame off. */
  private endOf(chunk: LiveChunk): number {
    return (
      chunk.anchorFrame + Math.ceil(chunk.framesLeft / this.playbackRate - 1e-6)
    );
  }

  private fill() {
    while (
      this.options &&
      this.nextContent < this.options.buffer.length &&
      (this.live.length < MIN_CHUNKS_AHEAD ||
        this.nextStart <
          this.now() + MIN_SECONDS_AHEAD * this.context.sampleRate)
    ) {
      this.scheduleNext(this.options);
    }
  }

  private scheduleNext(options: PlayOptions) {
    const { sampleRate } = this.context;
    const { buffer } = options;
    const chunkLength = Math.min(
      buffer.length,
      Math.round(options.chunkDuration * sampleRate)
    );
    const contentStart = this.nextContent;
    const chunkStart = contentStart - (contentStart % chunkLength);
    const contentEnd = Math.min(buffer.length, chunkStart + chunkLength);
    // Only when JS was too busy to schedule in time: an audible gap.
    const startFrame =
      this.nextStart < this.now() ? this.now() + this.delay() : this.nextStart;

    const source = this.context.createBufferSource({
      pitchCorrection: options.pitchCorrection,
    });
    source.buffer =
      chunkLength === buffer.length
        ? buffer
        : this.slice(buffer, chunkStart, contentEnd);
    source.playbackRate.value = this.playbackRate;
    source.connect(this.context.destination);

    const chunk: LiveChunk = {
      source,
      startFrame,
      contentStart,
      contentEnd,
      framesLeft: contentEnd - contentStart,
      anchorFrame: startFrame,
    };
    source.onended = () => {
      source.disconnect();
      this.live = this.live.filter((other) => other !== chunk);
      this.fill();
      if (this.live.length === 0) {
        this.options = null;
        this.onEnded();
      }
    };
    source.start(
      startFrame / sampleRate,
      (contentStart - chunkStart) / sampleRate
    );

    this.live.push(chunk);
    this.nextContent = contentEnd;
    this.nextStart = this.endOf(chunk);
  }

  private slice(buffer: AudioBuffer, start: number, end: number): AudioBuffer {
    const chunk = this.context.createBuffer(
      buffer.numberOfChannels,
      end - start,
      buffer.sampleRate
    );
    for (let channel = 0; channel < buffer.numberOfChannels; channel++) {
      chunk.copyToChannel(
        buffer.getChannelData(channel).subarray(start, end),
        channel
      );
    }
    return chunk;
  }
}

function release({ source }: LiveChunk) {
  source.onended = null;
  source.stop();
  source.disconnect();
}
