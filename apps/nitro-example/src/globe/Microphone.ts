import { AudioManager, AudioRecorder } from 'nitro-audio-api';

const sampleRate = 48_000;
/** Small, so that the snow follows the voice. */
const bufferLength = 2048;
/** Longer than any held note that is used. */
const longestSeconds = 6;

/** Records what is sung to the globe. */
export class Microphone {
  private readonly recorder = new AudioRecorder();
  private chunks: Float32Array[] = [];
  private rate = sampleRate;
  private isSessionSet = false;

  /** Whether the app may listen. The first time, it asks. */
  async isAllowed(): Promise<{ isAllowed: boolean; hasAsked: boolean }> {
    const status = await AudioManager.checkRecordingPermissions();
    if (status !== 'Undetermined') {
      return { isAllowed: status === 'Granted', hasAsked: false };
    }
    const answer = await AudioManager.requestRecordingPermissions();
    return { isAllowed: answer === 'Granted', hasAsked: true };
  }

  /** Reports how loud it is, 0–1, many times a second. */
  async start(onLevel: (level: number) => void): Promise<void> {
    if (!this.isSessionSet) {
      this.isSessionSet = true;
      // The music plays on, through the loudspeaker and not at the ear.
      AudioManager.setSystemOptions({
        ios: {
          category: 'playAndRecord',
          options: ['defaultToSpeaker', 'allowBluetoothA2DP'],
        },
      });
    }
    this.chunks = [];
    this.recorder.onAudioReady(
      { sampleRate, bufferLength, channelCount: 1 },
      ({ buffer }) => {
        this.rate = buffer.sampleRate;
        const samples = buffer.getChannelData(0).slice();
        const most = (longestSeconds * this.rate) / samples.length;
        if (this.chunks.length < most) this.chunks.push(samples);
        const power = samples.reduce((sum, sample) => sum + sample ** 2, 0);
        onLevel(Math.min(1, Math.sqrt(power / samples.length) * 6));
      }
    );
    await this.recorder.start();
  }

  async stop(): Promise<{ samples: Float32Array; sampleRate: number }> {
    await this.recorder.stop();
    this.recorder.clearOnAudioReady();
    const samples = new Float32Array(
      this.chunks.reduce((sum, chunk) => sum + chunk.length, 0)
    );
    let at = 0;
    for (const chunk of this.chunks) {
      samples.set(chunk, at);
      at += chunk.length;
    }
    this.chunks = [];
    return { samples, sampleRate: this.rate };
  }

  /** Gives the microphone back. */
  close(): void {
    this.recorder.clearOnAudioReady();
    if (this.recorder.isRecording()) this.recorder.stop().catch(console.error);
    if (!this.isSessionSet) return;
    AudioManager.setSystemOptions({ ios: { category: 'playback' } });
  }
}
