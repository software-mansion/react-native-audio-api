import { AudioContext } from 'nitro-audio-api';
import type {
  AudioBuffer,
  AudioBufferSourceNode,
  AudioNode,
  BiquadFilterNode,
  GainNode,
} from 'nitro-audio-api';

import { chords, stepsPerBar } from './songs';
import type { Song } from './songs';
import {
  renderBass,
  renderClap,
  renderHat,
  renderKick,
  renderPluck,
  renderRoom,
} from './sounds';

/** Reference pitches of the rendered instruments. */
const pluckMidi = 69;
const bassMidi = 45;

/** How far ahead of the audio clock steps are handed to the audio thread. */
const scheduleAheadSeconds = 0.35;
const scheduleIntervalMs = 60;
/** Quiet before the one-bar count-in. */
const leadInSeconds = 0.5;

/**
 * The whole band peaks at almost three times full scale. Turned down by this,
 * it stays within the limiter's curve, which rounds peaks off instead of
 * cutting them.
 */
const masterLevel = 1 / 3;
const limiterDrive = 1.1;

const openCutoff = 18_000;
const muffledCutoff = 420;

/** The intensity (0–1) from which each layer of the band joins in. */
const layerThresholds = { hat: 0.12, clap: 0.3, arpeggio: 0.55 } as const;

const pitchRatio = (midi: number, reference: number) =>
  2 ** ((midi - reference) / 12);

/**
 * Plays a song's backing track on the audio clock, and the melody notes the
 * player taps.
 */
export class Band {
  private readonly context = new AudioContext();
  private readonly sounds: Record<
    'kick' | 'clap' | 'hat' | 'bass' | 'pluck',
    AudioBuffer
  >;
  private readonly master: GainNode;
  private readonly tone: BiquadFilterNode;
  private readonly lead: GainNode;
  /** Everything the kick ducks. */
  private readonly pumped: GainNode;
  private readonly bass: GainNode;
  private readonly drums: GainNode;
  private readonly hats: GainNode;
  private readonly claps: GainNode;
  private readonly arpeggio: GainNode;

  private intensity = 0;
  private song: Song | null = null;
  private startTime = 0;
  private nextStep = 0;
  private timer = 0;
  /** Sounds that are scheduled or playing. */
  private readonly voices = new Set<AudioBufferSourceNode>();

  constructor() {
    const { context } = this;
    const buffer = (channels: Float32Array<ArrayBuffer>[]) => {
      const result = context.createBuffer(
        channels.length,
        channels[0].length,
        context.sampleRate
      );
      channels.forEach((samples, channel) =>
        result.copyToChannel(samples, channel)
      );
      return result;
    };
    const rate = context.sampleRate;
    this.sounds = {
      kick: buffer([renderKick(rate)]),
      clap: buffer([renderClap(rate)]),
      hat: buffer([renderHat(rate)]),
      bass: buffer([renderBass(rate, 110)]),
      pluck: buffer([renderPluck(rate, 440)]),
    };

    this.master = context.createGain();
    this.tone = context.createBiquadFilter();
    this.tone.type = 'lowpass';
    this.tone.frequency.value = openCutoff;
    const limiter = context.createWaveShaper();
    limiter.curve = Float32Array.from({ length: 1025 }, (_, i) =>
      Math.tanh(((i / 512 - 1) / masterLevel) * limiterDrive)
    );
    this.master.connect(this.tone);
    this.tone.connect(limiter);
    limiter.connect(context.destination);

    const bus = (level: number, output: AudioNode = this.master) => {
      const gain = context.createGain();
      gain.gain.value = level;
      gain.connect(output);
      return gain;
    };
    this.pumped = bus(1);
    this.bass = bus(0.42, this.pumped);
    this.drums = bus(0.75);
    this.lead = bus(0.8);
    this.hats = bus(0.55);
    this.claps = bus(0.5);
    this.arpeggio = bus(0.32, this.pumped);

    const room = context.createConvolver();
    room.buffer = buffer([renderRoom(rate), renderRoom(rate)]);
    const send = bus(0.35, room);
    room.connect(this.master);
    this.lead.connect(send);
    this.arpeggio.connect(send);
  }

  /**
   * Seconds since the song's first bar, as heard now. Negative during the
   * lead-in.
   */
  get songTime() {
    return this.context.getOutputTimestamp().contextTime - this.startTime;
  }

  async start(song: Song) {
    this.stop();
    // The last song's sounds would come back with the master's level.
    this.voices.forEach((voice) => {
      voice.stop();
      this.release(voice);
    });
    await this.context.resume();
    const now = this.context.currentTime;
    this.song = song;
    this.startTime = now + leadInSeconds + (stepsPerBar * 30) / song.bpm;
    this.nextStep = -stepsPerBar;
    this.intensity = 0;
    this.master.gain.cancelScheduledValues(now);
    this.master.gain.setValueAtTime(masterLevel, now);
    this.tone.frequency.cancelScheduledValues(now);
    this.tone.frequency.setValueAtTime(openCutoff, now);
    this.timer = setInterval(() => this.schedule(), scheduleIntervalMs);
  }

  stop() {
    clearInterval(this.timer);
    this.song = null;
    this.master.gain.setTargetAtTime(0, this.context.currentTime, 0.15);
  }

  /** How much of the band plays, 0–1: grows with the player's combo. */
  setIntensity(intensity: number) {
    this.intensity = intensity;
  }

  /** The melody note under the player's finger, right now. */
  playNote(midi: number) {
    this.play(
      this.sounds.pluck,
      this.lead,
      this.context.currentTime,
      pitchRatio(midi, pluckMidi)
    );
  }

  /** Ducks the whole mix under water for a moment. */
  muffle() {
    const now = this.context.currentTime;
    this.tone.frequency.cancelScheduledValues(now);
    this.tone.frequency.setTargetAtTime(muffledCutoff, now, 0.03);
    this.tone.frequency.setTargetAtTime(openCutoff, now + 0.45, 0.25);
  }

  private schedule() {
    const { song } = this;
    if (!song) return;
    const stepSeconds = 30 / song.bpm;
    const horizon = this.context.currentTime + scheduleAheadSeconds;
    for (;;) {
      const time = this.startTime + this.nextStep * stepSeconds;
      if (time > horizon) return;
      this.playStep(song, this.nextStep, time, stepSeconds);
      this.nextStep += 1;
    }
  }

  private playStep(
    song: Song,
    step: number,
    time: number,
    stepSeconds: number
  ) {
    const { sounds, intensity } = this;
    // The count-in: a hat per beat.
    if (step < 0) {
      if (step % 2 === 0) this.play(sounds.hat, this.drums, time);
      return;
    }
    const bar = Math.floor(step / stepsPerBar);
    const chord = song.harmony[bar];
    if (!chord) return;

    const position = step % stepsPerBar;
    const plays = (steps: string) => steps[position] === 'x';
    const [root, ...triad] = chords[chord];
    if (plays(song.groove.kick)) {
      this.play(sounds.kick, this.drums, time);
      this.pumped.gain.setValueAtTime(0.3, time);
      this.pumped.gain.linearRampToValueAtTime(1, time + stepSeconds * 0.9);
    }
    if (plays(song.groove.clap) && intensity >= layerThresholds.clap) {
      this.play(sounds.clap, this.claps, time);
    }
    if (plays(song.groove.hat) && intensity >= layerThresholds.hat) {
      this.play(sounds.hat, this.hats, time);
    }
    if (plays(song.groove.bass)) {
      this.play(sounds.bass, this.bass, time, pitchRatio(root, bassMidi));
    }
    if (intensity < layerThresholds.arpeggio) return;
    for (const half of [0, 1]) {
      const midi = triad[(step * 2 + half) % triad.length] + 12;
      const at = time + half * stepSeconds * 0.5;
      this.play(sounds.pluck, this.arpeggio, at, pitchRatio(midi, pluckMidi));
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
   * the audio graph, where hundreds of them add up to dropouts.
   */
  private release(voice: AudioBufferSourceNode) {
    voice.onended = null;
    voice.disconnect();
    this.voices.delete(voice);
  }
}
