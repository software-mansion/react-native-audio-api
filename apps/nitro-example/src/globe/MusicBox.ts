import { AudioContext } from 'nitro-audio-api';
import type {
  AudioBuffer,
  AudioBufferSourceNode,
  AudioNode,
  GainNode,
} from 'nitro-audio-api';

import { Mechanism } from './mechanism';
import { renderGlass, renderHall, renderTine } from './sounds';
import {
  chordAt,
  highestMidi,
  lowestMidi,
  notesAt,
  stepSeconds,
} from './tune';

/** Reference pitches of the rendered sounds. */
const tineMidi = 72;
const glassMidi = 96;

/** Short, so that the tune follows a shake quickly. */
const scheduleAheadSeconds = 0.2;
const scheduleIntervalMs = 60;

const masterLevel = 1 / 3;
const limiterDrive = 1.1;
const fadeOutSeconds = 0.15;

/** Below this speed the pitch sinks, by up to `droopCents` at a standstill. */
const droopSpeed = 0.7;
const droopCents = 60;

/** Tinkles set off by a full-strength shake, and how long they are spread over. */
const tinklesPerShake = 40;
const flurrySeconds = 1.5;
/**
 * Shakes come up to ten times a second: tinkles beyond this many live voices
 * are dropped. The tune always plays.
 */
const maxVoices = 160;
/** Places in the stereo image the tinkles are spread over. */
const flurryPans = [-0.9, 0.5, -0.4, 0.9, -0.65, 0.2, -0.15, 0.7];

const pitchRatio = (midi: number, reference: number) =>
  2 ** ((midi - reference) / 12);

const pick = <T>(items: readonly T[]) =>
  items[Math.floor(Math.random() * items.length)];

/** What the globe draws of the music. */
export interface MusicBoxEvents {
  /**
   * A note of the tune, heard `delay` seconds from now. Pitch goes from the
   * tune's lowest note (0) to its highest (1).
   */
  onChime: (pitch: number, delay: number) => void;
  /** The speed changed: 0 is stopped, 1 is the tune's tempo. */
  onSpeed: (speed: number) => void;
}

/**
 * A wind-up music box: shaking winds its spring, and the tune slows down as the
 * spring runs out, until it stops.
 */
export class MusicBox {
  private readonly context = new AudioContext();
  private readonly mechanism = new Mechanism(
    stepSeconds,
    (step) => notesAt(step).length === 0
  );
  private readonly tine: AudioBuffer;
  private readonly glass: AudioBuffer;
  private readonly master: GainNode;
  private readonly melody: GainNode;
  private readonly backing: GainNode;
  private readonly flurry: AudioNode[];
  /** Sounds that are scheduled or playing. */
  private readonly voices = new Set<AudioBufferSourceNode>();
  private timer = 0;
  private reportedSpeed = 0;
  private isClosed = false;

  constructor(private readonly events: MusicBoxEvents) {
    const { context } = this;
    const rate = context.sampleRate;
    const buffer = (channels: Float32Array<ArrayBuffer>[]) => {
      const result = context.createBuffer(
        channels.length,
        channels[0].length,
        rate
      );
      channels.forEach((samples, channel) =>
        result.copyToChannel(samples, channel)
      );
      return result;
    };
    this.tine = buffer([renderTine(rate, 440 * pitchRatio(tineMidi, 69))]);
    this.glass = buffer([renderGlass(rate, 440 * pitchRatio(glassMidi, 69))]);

    const bus = (level: number, output: AudioNode) => {
      const gain = context.createGain();
      gain.gain.value = level;
      gain.connect(output);
      return gain;
    };
    const limiter = context.createWaveShaper();
    limiter.curve = Float32Array.from({ length: 1025 }, (_, i) =>
      Math.tanh(((i / 512 - 1) / masterLevel) * limiterDrive)
    );
    limiter.connect(context.destination);
    this.master = bus(masterLevel, limiter);

    const hall = context.createConvolver();
    hall.buffer = buffer([renderHall(rate), renderHall(rate)]);
    hall.connect(this.master);
    const send = bus(0.45, hall);

    this.melody = bus(0.8, this.master);
    this.backing = bus(0.4, this.master);
    this.melody.connect(send);
    this.backing.connect(send);
    this.flurry = flurryPans.map((pan, index) => {
      const panner = context.createStereoPanner();
      panner.pan.value = pan;
      panner.connect(this.master);
      panner.connect(send);
      // Every other place is further away.
      return bus(index % 2 === 0 ? 0.16 : 0.07, panner);
    });
  }

  /** Starts silent, waiting to be wound. */
  async start(): Promise<void> {
    await this.context.resume();
    if (this.isClosed || this.timer) return;
    this.timer = setInterval(() => this.schedule(), scheduleIntervalMs);
    this.schedule();
  }

  /** Winds the spring and rattles the snow. Strength is 0–1. */
  wind(strength: number): void {
    if (!this.timer) return;
    this.mechanism.wind(strength);
    this.schedule();
    this.rattle(Math.min(1, Math.max(0, strength)));
  }

  /** Fades out and frees the audio context. The box can't be used again. */
  close(): void {
    if (this.isClosed) return;
    this.isClosed = true;
    clearInterval(this.timer);
    this.timer = 0;
    this.master.gain.setTargetAtTime(
      0,
      this.context.currentTime,
      fadeOutSeconds / 4
    );
    setTimeout(() => {
      this.voices.forEach((voice) => {
        voice.stop();
        this.release(voice);
      });
      this.context.close().catch(console.error);
    }, fadeOutSeconds * 1000);
  }

  private schedule() {
    const now = this.context.currentTime;
    const heardNow = this.context.getOutputTimestamp().contextTime;
    const steps = this.mechanism.turn(now, now + scheduleAheadSeconds);
    for (const { step, time, speed } of steps) {
      const droop = Math.max(0, 1 - speed / droopSpeed) * droopCents;
      for (const { midi, isMelody } of notesAt(step)) {
        this.play(
          this.tine,
          isMelody ? this.melody : this.backing,
          time,
          pitchRatio(midi - droop / 100, tineMidi)
        );
        this.events.onChime(
          (midi - lowestMidi) / (highestMidi - lowestMidi),
          Math.max(0, time - heardNow)
        );
      }
    }
    const { speed } = this.mechanism;
    if (speed !== this.reportedSpeed) {
      this.reportedSpeed = speed;
      this.events.onSpeed(speed);
    }
  }

  /** The snow against the glass: a cloud of tinkles in the current chord. */
  private rattle(strength: number) {
    const now = this.context.currentTime;
    const chord = chordAt(this.mechanism.currentStep);
    const count = Math.min(
      Math.round(strength * tinklesPerShake),
      maxVoices - this.voices.size
    );
    for (let i = 0; i < count; i++) {
      // Two or three octaves above the chord, most of them early.
      const midi = pick(chord) + pick([24, 36, 36]);
      const time = now + Math.random() ** 2 * flurrySeconds;
      this.play(
        this.glass,
        pick(this.flurry),
        time,
        pitchRatio(midi, glassMidi)
      );
    }
  }

  private play(sound: AudioBuffer, output: AudioNode, time: number, rate = 1) {
    const source = this.context.createBufferSource();
    source.buffer = sound;
    source.playbackRate.value = rate;
    source.connect(output);
    source.onended = () => this.release(source);
    this.voices.add(source);
    source.start(time);
  }

  /**
   * Clears `onended` too: a handler that stays set keeps the finished sound in
   * the audio graph.
   */
  private release(voice: AudioBufferSourceNode) {
    voice.onended = null;
    voice.disconnect();
    this.voices.delete(voice);
  }
}
