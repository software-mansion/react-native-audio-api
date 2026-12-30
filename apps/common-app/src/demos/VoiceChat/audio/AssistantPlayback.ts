import type {
  AudioBuffer,
  AudioBufferSourceNode,
  AudioContext,
} from 'react-native-audio-api';
import { SAMPLE_RATE } from './pcm';

type AssistantAudio = {
  itemId: string;
  contentIndex: number;
  renderedMs: number;
};

/**
 * How far ahead a buffer starts when nothing is playing. Without it the start
 * time has passed by the time it gets there, and the next buffer overlaps it.
 */
const START_DELAY_SECONDS = 0.05;

export class AssistantPlayback {
  private readonly sources = new Set<AudioBufferSourceNode>();
  /** When the last scheduled buffer ends. */
  private endTime = 0;
  private speaking = false;
  private closed = false;
  private generation = 0;
  private decodeChain: Promise<void> = Promise.resolve();
  private activeAudio: AssistantAudio | null = null;
  private responseDone = true;
  private pendingBuffers = 0;

  constructor(
    private readonly context: AudioContext,
    private readonly canPlay: () => boolean,
    private readonly onError: (message: string) => void,
    private readonly onSpeakingChange: (speaking: boolean) => void
  ) {}

  /** Starts on the very frame the previous buffer ends, so that they join up. */
  private schedule(buffer: AudioBuffer, audio: AssistantAudio | null): void {
    const source = this.context.createBufferSource();
    source.buffer = buffer;
    source.connect(this.context.destination);
    source.onended = () => {
      // A source with a handler is never freed, and its buffer with it.
      source.onended = null;
      this.sources.delete(source);
      if (this.closed || !this.canPlay()) {
        return;
      }
      this.pendingBuffers -= 1;
      if (audio) {
        audio.renderedMs += buffer.duration * 1000;
      }
      if (this.pendingBuffers === 0) {
        this.setSpeaking(false);
      }
    };

    const { currentTime } = this.context;
    const startTime =
      this.endTime > currentTime
        ? this.endTime
        : currentTime + START_DELAY_SECONDS;
    source.start(startTime);
    this.endTime = startTime + buffer.duration;
    this.sources.add(source);
  }

  private stopSources(): void {
    for (const source of this.sources) {
      source.onended = null;
      source.stop();
      source.disconnect();
    }
    this.sources.clear();
    this.endTime = 0;
  }

  private setSpeaking(speaking: boolean) {
    if (this.speaking !== speaking) {
      this.speaking = speaking;
      this.onSpeakingChange(speaking);
    }
  }

  enqueue(
    base64: string,
    itemId: string | undefined,
    contentIndex: number
  ): void {
    if (this.closed) {
      return;
    }
    if (
      itemId &&
      (this.activeAudio?.itemId !== itemId ||
        this.activeAudio.contentIndex !== contentIndex)
    ) {
      this.activeAudio = { itemId, contentIndex, renderedMs: 0 };
    }
    const audio = itemId ? this.activeAudio : null;
    this.pendingBuffers += 1;
    this.responseDone = false;
    const generation = this.generation;
    const isCurrent = () =>
      !this.closed && this.canPlay() && generation === this.generation;
    this.decodeChain = this.decodeChain
      .then(async () => {
        if (!isCurrent()) {
          return;
        }
        const buffer = await this.context.decodePCMInBase64(
          base64,
          SAMPLE_RATE,
          1,
          false
        );
        if (!isCurrent()) {
          return;
        }
        this.schedule(buffer, audio);
        this.setSpeaking(true);
      })
      .catch((error) => {
        if (isCurrent()) {
          this.onError(`Could not play response audio: ${String(error)}`);
        }
      });
  }

  finishResponse(): void {
    this.responseDone = true;
  }

  interrupt(): AssistantAudio | null {
    const unfinished = this.pendingBuffers > 0 || !this.responseDone;
    const audio = unfinished ? this.activeAudio : null;
    this.activeAudio = null;
    this.responseDone = true;
    this.generation += 1;
    this.pendingBuffers = 0;
    this.stopSources();
    this.setSpeaking(false);
    return audio;
  }

  close(): void {
    this.closed = true;
    try {
      this.interrupt();
    } catch {
      // Stopping the sources can race with a native audio-context teardown.
    }
  }
}
