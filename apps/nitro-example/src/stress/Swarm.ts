import { AudioContext } from 'nitro-audio-api';
import type {
  AudioBuffer,
  AudioBufferSourceNode,
  GainNode,
} from 'nitro-audio-api';

const loopSeconds = 2;
const bellFrequency = 880;
/** Semitones from the rendered bell: a scale in which everything fits together. */
const scale = [-24, -19, -17, -12, -10, -8, -5, -3, 0, 2, 4, 7, 9, 12];
const pans = [-1, -0.7, -0.4, -0.1, 0.1, 0.4, 0.7, 1];
/** Voices started or stopped per tick, so that a jump doesn't stall the UI. */
const voicesPerTick = 40;
const tickMs = 16;
const meterMs = 1000;

/** A bell that has faded out by the time the loop starts again. */
function renderBell(sampleRate: number) {
  return Float32Array.from({ length: loopSeconds * sampleRate }, (_, index) => {
    const time = index / sampleRate;
    const partial = (ratio: number, decay: number) =>
      Math.sin(2 * Math.PI * bellFrequency * ratio * time) *
      Math.exp(-time * decay);
    const ring =
      partial(1, 3.5) + partial(2.76, 7) * 0.4 + partial(5.4, 14) * 0.2;
    return ring * Math.min(1, time * 800) * (1 - time / loopSeconds) * 0.5;
  });
}

/** Any number of bells, each a looping source with its own pitch and rhythm. */
export class Swarm {
  private readonly context = new AudioContext();
  private readonly bell: AudioBuffer;
  private readonly master: GainNode;
  private readonly places: GainNode[];
  private readonly voices: AudioBufferSourceNode[] = [];
  private target = 0;
  private filler = 0;
  private meter = 0;
  private isClosed = false;

  /**
   * `onCount` hears how many voices play, `onPace` how fast the audio clock ran
   * over the last second: 1 is real time, and less means dropouts.
   */
  constructor(
    private readonly onCount: (count: number) => void,
    private readonly onPace: (pace: number) => void
  ) {
    const { context } = this;
    const samples = renderBell(context.sampleRate);
    this.bell = context.createBuffer(1, samples.length, context.sampleRate);
    this.bell.copyToChannel(samples, 0);
    this.master = context.createGain();
    this.master.gain.value = 0;
    this.master.connect(context.destination);
    this.places = pans.map((pan) => {
      const panner = context.createStereoPanner();
      panner.pan.value = pan;
      panner.connect(this.master);
      const place = context.createGain();
      place.connect(panner);
      return place;
    });
  }

  async start() {
    await this.context.resume();
    if (this.isClosed) return;
    let audio = this.context.currentTime;
    let wall = performance.now();
    this.meter = setInterval(() => {
      const [nextAudio, nextWall] = [
        this.context.currentTime,
        performance.now(),
      ];
      this.onPace(((nextAudio - audio) * 1000) / (nextWall - wall));
      [audio, wall] = [nextAudio, nextWall];
    }, meterMs);
  }

  setCount(count: number) {
    this.target = count;
    if (!this.filler) this.filler = setInterval(() => this.fill(), tickMs);
  }

  close() {
    this.isClosed = true;
    clearInterval(this.filler);
    clearInterval(this.meter);
    this.voices.forEach((voice) => voice.stop());
    this.context.close().catch(console.error);
  }

  private fill() {
    const { voices, target } = this;
    for (let i = 0; i < voicesPerTick && voices.length !== target; i++) {
      if (voices.length < target) this.add();
      else this.remove();
    }
    // Voices that don't line up add up like noise: with the root of their number.
    const level = 0.5 / Math.sqrt(Math.max(4, voices.length));
    this.master.gain.setTargetAtTime(level, this.context.currentTime, 0.05);
    this.onCount(voices.length);
    if (voices.length === target) {
      clearInterval(this.filler);
      this.filler = 0;
    }
  }

  private add() {
    const { context, voices } = this;
    const voice = context.createBufferSource();
    voice.buffer = this.bell;
    voice.loop = true;
    const semitones = scale[Math.floor(Math.random() * scale.length)];
    // Slightly out of tune, so no two bells ever ring in step.
    const detune = (Math.random() - 0.5) * 0.08;
    voice.playbackRate.value = 2 ** ((semitones + detune) / 12);
    voice.connect(this.places[voices.length % this.places.length]);
    voice.start(0, Math.random() * loopSeconds);
    voices.push(voice);
  }

  private remove() {
    const voice = this.voices.pop();
    voice?.stop();
    voice?.disconnect();
  }
}
