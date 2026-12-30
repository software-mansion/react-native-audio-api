import { AudioContext } from 'nitro-audio-api';
import type {
  AudioBuffer,
  AudioBufferSourceNode,
  AudioNode,
  BiquadFilterNode,
  GainNode,
} from 'nitro-audio-api';

import type { Burst, SkyPlace } from 'app-snowglobe';

import { Mechanism } from './mechanism';
import {
  renderBell,
  renderBoom,
  renderCreak,
  renderFire,
  renderGlass,
  renderHall,
  renderParlour,
  renderPurr,
  renderRocket,
  renderRush,
  renderSlide,
  renderThud,
  renderTine,
  renderVoice,
  renderWind,
} from './sounds';
import { chordAt, highestMidi, lowestMidi, notesAt, stepSeconds } from './tune';
import {
  arrivalAngle,
  cat,
  church,
  earsAt,
  earsInHouse,
  followSeconds,
  harmonyBelow,
  hearth,
  moveListener,
  placeSound,
  singers,
} from './village';
import type { Voice } from './voice';

/** Reference pitches of the rendered sounds. */
const tineMidi = 72;
const glassMidi = 96;
const bellMidi = 60;
const voiceMidi = 72;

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

/**
 * The camera's flights, in seconds, as SnowGlobeCamera.swift times them, and
 * when the glass has gone out of sight, or comes back.
 */
export const flightSeconds = { in: 3.4, out: 3.65 };
const crossingSeconds = { in: 2.6, out: 1.1 };
/** The walk into the house and back, and when it passes the door. */
export const walkSeconds = { in: 3.5, out: 2.6 };
const doorstepSeconds = { in: 2.7, out: 0.6 };
/** When the door starts to close behind the listener, and when it is shut. */
const closingSeconds = 1.55;
const shutSeconds = 2.45;
const rushSeconds = 2.2;
/** From outside, the music box plays behind glass. */
const outsideCutoff = 850;
const insideCutoff = 18_000;
/** Inside, the music box steps back behind the village. */
const outsideLevel = 1;
const insideLevel = 0.45;
/** What is left of the village behind the walls of the house. */
const indoorsCutoff = 700;
const indoorsLevel = 0.55;
/** What an open door lets out of the room. */
const doorLevel = 0.3;
/** The wind, outdoors and through the walls, where it would only be a rumble. */
const windLevel = { outdoors: 1, indoors: 0.1 };
const fireLevel = 1.5;
const parlourLevel = 0.5;
/** The cat purrs for a few breaths, then keeps quiet for a while. */
const purrLevel = 0.14;
const purrSeconds = 2.6;
const purrBreaths = 2;
const purrPauseSeconds = { min: 14, max: 30 };
/** When the sound of sliding snow is at its loudest. */
const slidePeakSeconds = 0.7;
/** The church's bell rings on every second bar. */
const stepsPerToll = 16;

/** How long a rocket climbs, as SnowGlobeShader.swift draws it. */
const climbSeconds = 1.2;
/** The boom lands on the flash; only its echo off the houses comes later. */
const echoLag = 0.31;
const skyLevel = 0.9;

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
  /** A note of the melody, heard `delay` seconds from now. */
  onSing: (delay: number) => void;
  /** The church's bell strikes, `delay` seconds from now. */
  onToll: (delay: number) => void;
  /** The speed changed: 0 is stopped, 1 is the tune's tempo. */
  onSpeed: (speed: number) => void;
  /**
   * A rocket goes up to this place, or where the sky was touched, and bursts
   * `delay` seconds from now. Answers with where that is in the village.
   */
  onLaunch: (delay: number, place?: SkyPlace) => Burst | undefined;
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
  private readonly bell: AudioBuffer;
  private readonly voiceSounds: AudioBuffer[];
  private readonly rush: AudioBuffer;
  private readonly gusts: AudioBuffer;
  private readonly creak: AudioBuffer;
  private readonly thud: AudioBuffer;
  private readonly fire: AudioBuffer;
  private readonly purr: AudioBuffer;
  private readonly slide: AudioBuffer;
  private readonly rocket: AudioBuffer;
  private readonly boom: AudioBuffer;
  private readonly master: GainNode;
  /** The globe's glass, between the listener and the music box. */
  private readonly pane: BiquadFilterNode;
  private readonly boxLevel: GainNode;
  /** Everything only heard inside. */
  private readonly village: GainNode;
  private readonly steeple: AudioNode;
  private readonly choir: AudioNode[];
  /** The walls of the house, between the village and a listener in it. */
  private readonly walls: BiquadFilterNode;
  private readonly wallLevel: GainNode;
  private readonly air: GainNode;
  /** Everything only heard in the house. */
  private readonly room: GainNode;
  private readonly breeze: GainNode;
  private readonly basket: AudioNode;
  private readonly fireplace: AudioNode;
  private nextPurr = Infinity;
  private isIndoors = false;
  /** From when on the village is heard: never, outside. */
  private villageFrom = Infinity;
  private readonly sky: GainNode;
  /** Who the carollers sing like, once somebody has sung to them. */
  private guest: { sound: AudioBuffer; midi: number } | null = null;
  private readonly melody: GainNode;
  private readonly backing: GainNode;
  private readonly flurry: AudioNode[];
  /** Sounds that are scheduled or playing, and when they start. */
  private readonly voices = new Map<AudioBufferSourceNode, number>();
  private timer = 0;
  private reportedSpeed = 0;
  /** The last step of the tune that was scheduled, and when it is heard. */
  private lastStep = { step: 0, time: 0 };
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

    this.bell = buffer([renderBell(rate, 440 * pitchRatio(bellMidi, 69))]);
    this.voiceSounds = singers.map((_, index) =>
      buffer([renderVoice(rate, 440 * pitchRatio(voiceMidi, 69), index * 2.1)])
    );
    this.rush = buffer([renderRush(rate, rushSeconds)]);
    this.gusts = buffer([renderWind(rate, 7), renderWind(rate, 7)]);
    this.creak = buffer([renderCreak(rate)]);
    this.thud = buffer([renderThud(rate)]);
    this.fire = buffer(renderFire(rate, 9));
    this.purr = buffer([renderPurr(rate, purrSeconds)]);
    this.slide = buffer([renderSlide(rate)]);
    this.rocket = buffer([renderRocket(rate, climbSeconds)]);
    this.boom = buffer([renderBoom(rate)]);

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

    this.air = bus(0.45, this.master);
    this.wallLevel = bus(1, this.master);
    this.wallLevel.connect(send);
    this.walls = context.createBiquadFilter();
    this.walls.type = 'lowpass';
    this.walls.frequency.value = insideCutoff;
    this.walls.connect(this.wallLevel);

    this.boxLevel = bus(outsideLevel, this.walls);
    this.pane = context.createBiquadFilter();
    this.pane.type = 'lowpass';
    this.pane.frequency.value = outsideCutoff;
    this.pane.connect(this.boxLevel);
    this.melody = bus(0.8, this.pane);
    this.backing = bus(0.4, this.pane);

    this.village = bus(0, this.walls);
    this.sky = bus(skyLevel, this.village);
    this.breeze = bus(windLevel.outdoors, this.village);
    this.steeple = bus(2.6, placeSound(context, church, this.village));
    this.choir = singers.map((place) =>
      bus(1.5, placeSound(context, place, this.village))
    );
    this.room = bus(0, this.master);
    const parlour = context.createConvolver();
    parlour.buffer = buffer([renderParlour(rate), renderParlour(rate)]);
    parlour.connect(bus(parlourLevel, this.master));
    this.room.connect(parlour);
    this.fireplace = bus(fireLevel, placeSound(context, hearth, this.room));
    this.basket = bus(purrLevel, placeSound(context, cat, this.room));
    moveListener(context.listener, earsAt(arrivalAngle), 0, followSeconds);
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
    const { currentTime } = this.context;
    this.play(this.gusts, this.breeze, currentTime).loop = true;
    this.play(this.fire, this.fireplace, currentTime).loop = true;
  }

  /** Winds the spring and rattles the snow. Strength is 0–1. */
  wind(strength: number): void {
    if (!this.timer) return;
    this.mechanism.wind(strength);
    this.schedule();
    this.rattle(Math.min(1, Math.max(0, strength)), this.context.currentTime);
  }

  /** Opens or closes the glass in time with the camera's flight. */
  setInside(isInside: boolean): void {
    const now = this.context.currentTime;
    const crossing = now + crossingSeconds[isInside ? 'in' : 'out'];
    // It opens up gradually, over the time the glass takes to go by.
    this.pane.frequency.setTargetAtTime(
      isInside ? insideCutoff : outsideCutoff,
      crossing - 0.35,
      0.2
    );
    this.boxLevel.gain.setTargetAtTime(
      isInside ? insideLevel : outsideLevel,
      crossing - 0.2,
      0.25
    );
    this.village.gain.setTargetAtTime(
      isInside ? 1 : 0,
      crossing - (isInside ? 0.5 : 0.2),
      0.25
    );
    this.play(this.rush, this.air, Math.max(now, crossing - rushSeconds / 2));
    this.villageFrom = isInside ? crossing - 0.3 : Infinity;
    if (!isInside) return;
    // There is always music to arrive to, and a bell to say welcome.
    this.mechanism.windFully();
    this.toll(this.mechanism.currentStep, crossing + 0.15);
  }

  /** Opens the door and walks into the house, or back out and shuts it. */
  setIndoors(isIndoors: boolean): void {
    this.isIndoors = isIndoors;
    const { context, room } = this;
    const now = context.currentTime;
    const doorstep = now + doorstepSeconds[isIndoors ? 'in' : 'out'];
    this.walls.frequency.setTargetAtTime(
      isIndoors ? indoorsCutoff : insideCutoff,
      doorstep - 0.2,
      0.12
    );
    this.breeze.gain.setTargetAtTime(
      windLevel[isIndoors ? 'indoors' : 'outdoors'],
      doorstep - 0.2,
      0.15
    );
    this.nextPurr = isIndoors ? doorstep + 3 : Infinity;
    this.wallLevel.gain.setTargetAtTime(
      isIndoors ? indoorsLevel : 1,
      doorstep - 0.2,
      0.15
    );
    this.play(this.creak, this.master, now + (isIndoors ? 0 : closingSeconds));
    if (isIndoors) {
      room.gain.setTargetAtTime(doorLevel, now + 0.1, 0.25);
      room.gain.setTargetAtTime(1, doorstep - 0.2, 0.2);
    } else {
      room.gain.setTargetAtTime(doorLevel, doorstep - 0.1, 0.15);
      room.gain.setTargetAtTime(0, now + shutSeconds - 0.1, 0.05);
      this.play(this.thud, this.master, now + shutSeconds);
    }
  }

  /**
   * Turns the listener with the camera: the globe's angle in the village, the
   * head's in the house. A walk to there takes longer than a look.
   */
  look(angle: number, seconds = followSeconds): void {
    const ears = this.isIndoors ? earsInHouse(angle) : earsAt(angle);
    const { listener, currentTime } = this.context;
    moveListener(listener, ears, currentTime, seconds);
  }

  /** The church's snow coming down, a piece at each of these times from now. */
  dropSnow(times: readonly number[]): void {
    const { currentTime } = this.context;
    for (const time of times) {
      const piece = this.context.createGain();
      piece.gain.value = 0.35 + 0.65 * Math.random();
      piece.connect(this.steeple);
      // Its hiss is at its loudest a while after it starts.
      const start = Math.max(0, time - slidePeakSeconds);
      const pitch = 0.75 + 0.5 * Math.random();
      const slide = this.play(this.slide, piece, currentTime + start, pitch);
      slide.onended = () => {
        this.release(slide);
        piece.disconnect();
      };
    }
  }

  /** Winds the music box to play for this long. */
  playFor(seconds: number): void {
    this.mechanism.playFor(seconds);
  }

  /**
   * Seconds from now until the first quarter note that is at least this far
   * away, as long as the tune keeps its tempo.
   */
  untilBeat(seconds: number): number {
    const now = this.context.currentTime;
    const { step, time } = this.lastStep;
    const steps = Math.ceil((now + seconds - time) / stepSeconds);
    return time + (steps + ((step + steps) % 2)) * stepSeconds - now;
  }

  /** Rings the church's bell, whatever the tune does. */
  ring(): void {
    this.toll(this.mechanism.currentStep, this.context.currentTime + 0.22);
  }

  /**
   * Sends up a rocket to where the sky was touched, or to a place in the view.
   * It can't burst before it has climbed.
   */
  launch(burstsIn = climbSeconds, at?: SkyPlace): void {
    const now = this.context.currentTime;
    const time = now + Math.max(climbSeconds, burstsIn);
    const heardNow = this.context.getOutputTimestamp().contextTime;
    const burst = this.events.onLaunch(time - heardNow, at);
    if (!burst) return;
    const { x, y, z } = burst;
    const spot = (level: number, side: 1 | -1) => {
      const place = { x: x * side, y, z: z * side };
      const panner = placeSound(this.context, place, this.sky);
      // The sky is equally loud everywhere: only the direction counts.
      panner.rolloffFactor = 0;
      const gain = this.context.createGain();
      gain.gain.value = level;
      gain.connect(panner);
      return { gain, panner };
    };
    const vary = (amount: number) => 1 + amount * (Math.random() - 0.5);
    const pitch = vary(0.5);
    const sky = spot(vary(0.4), 1);
    // The houses throw it back from the other side.
    const houses = spot(0.22, -1);
    this.play(this.rocket, sky.gain, time - climbSeconds);
    this.play(this.boom, sky.gain, time, pitch);
    const echo = this.play(
      this.boom,
      houses.gain,
      time + echoLag,
      pitch * 0.92
    );
    // It ends last. Nodes left connected would add up, and be heard as dropouts.
    echo.onended = () => {
      this.release(echo);
      for (const { gain, panner } of [sky, houses]) {
        gain.disconnect();
        panner.disconnect();
      }
    };
  }

  /** Silence, for the microphone. */
  hush(isHushed: boolean): void {
    this.master.gain.setTargetAtTime(
      isHushed ? 0 : masterLevel,
      this.context.currentTime,
      0.04
    );
  }

  /** From now on the carollers sing with this voice. */
  setVoice({ samples, midi }: Voice, sampleRate: number): void {
    const sound = this.context.createBuffer(1, samples.length, sampleRate);
    sound.copyToChannel(samples, 0);
    this.guest = { sound, midi };
  }

  /** How many sounds play right now. */
  get voicesPlaying(): number {
    const { currentTime } = this.context;
    let count = 0;
    for (const start of this.voices.values()) {
      if (start <= currentTime) count += 1;
    }
    return count;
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
      [...this.voices.keys()].forEach((voice) => {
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
      this.lastStep = { step, time };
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
        if (!isMelody) continue;
        this.events.onSing(Math.max(0, time - heardNow));
        if (time >= this.villageFrom) this.sing(step, midi - 12, time);
      }
      if (time >= this.villageFrom && step % stepsPerToll === 0) {
        this.toll(step, time);
      }
    }
    if (now >= this.nextPurr) this.purrFor(purrBreaths, now);
    const { speed } = this.mechanism;
    if (speed !== this.reportedSpeed) {
      this.reportedSpeed = speed;
      this.events.onSpeed(speed);
    }
  }

  private purrFor(breaths: number, from: number) {
    for (let breath = 0; breath < breaths; breath++) {
      this.play(this.purr, this.basket, from + breath * purrSeconds);
    }
    const { min, max } = purrPauseSeconds;
    this.nextPurr =
      from + breaths * purrSeconds + min + Math.random() * (max - min);
  }

  private toll(step: number, time: number) {
    const [root] = chordAt(step);
    this.play(this.bell, this.steeple, time, pitchRatio(root, bellMidi));
    const heardNow = this.context.getOutputTimestamp().contextTime;
    this.events.onToll(Math.max(0, time - heardNow));
  }

  /** The carollers: the first one takes the melody, the others the chord below. */
  private sing(step: number, melody: number, time: number) {
    const chord = chordAt(step);
    const { guest } = this;
    // In the octave the guest sang in, so that they still sound like themselves.
    const octaves = guest ? 12 * Math.round((guest.midi - voiceMidi) / 12) : 0;
    [melody, ...harmonyBelow(melody, chord, singers.length - 1)].forEach(
      (midi, index) => {
        if (!guest) {
          const rate = pitchRatio(midi, voiceMidi);
          this.play(this.voiceSounds[index], this.choir[index], time, rate);
          return;
        }
        // One voice three times would be one loud voice: nobody is exactly in tune or in time.
        const detune = (index - 1) * 0.07;
        const rate = pitchRatio(midi + octaves + detune, guest.midi);
        const late = index * 0.014;
        this.play(guest.sound, this.choir[index], time + late, rate);
      }
    );
  }

  /** The snow against the glass: a cloud of tinkles in the current chord. */
  private rattle(strength: number, from: number) {
    const chord = chordAt(this.mechanism.currentStep);
    const count = Math.min(
      Math.round(strength * tinklesPerShake),
      maxVoices - this.voices.size
    );
    for (let i = 0; i < count; i++) {
      // Two or three octaves above the chord, most of them early.
      const midi = pick(chord) + pick([24, 36, 36]);
      const time = from + Math.random() ** 2 * flurrySeconds;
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
    this.voices.set(source, time);
    source.start(time);
    return source;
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
