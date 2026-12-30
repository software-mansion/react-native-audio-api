import type {
  AudioListener,
  AudioNode,
  BaseAudioContext,
} from 'nitro-audio-api';

/**
 * Where things stand in the village, as VillageShader.swift and
 * SnowGlobeShader.swift draw them: one unit is the globe's radius. Change both
 * together.
 */
export const church = { x: 0.05, y: -0.1, z: 0.63 };
export const singers = [
  { x: 0.525, y: -0.4, z: 0.235 },
  { x: 0.575, y: -0.4, z: 0.185 },
  { x: 0.6, y: -0.4, z: 0.255 },
];
/** The fireplace and the cat, in the red house. */
export const hearth = { x: 0.458, y: -0.44, z: -0.174 };
export const cat = { x: 0.492, y: -0.45, z: -0.104 };

/** Where the listener stands, and the way they face: 0 is towards -z. */
export interface Ears {
  x: number;
  y: number;
  z: number;
  yaw: number;
}

const cameraHeight = -0.3;

/**
 * How far from the tree the camera is at an angle of its walk: it steps back
 * for the church. `distance(at:)` in SnowGlobeCamera.swift is the same.
 */
function ringDistance(angle: number) {
  const turns = Math.round((angle + 0.1) / (2 * Math.PI));
  const away = (angle + 0.1 - turns * 2 * Math.PI) / 0.5;
  return 0.94 + 0.26 * Math.exp(-(away ** 2));
}

/** In front of the fireplace, looking at it. */
const inHouse: Ears = { x: 0.565, y: -0.405, z: 0.024, yaw: -0.495 };

/** Where the camera arrives: the tree straight ahead, the church on the right. */
export const arrivalAngle = 0.385;

/** Matches how fast the camera follows a finger. */
export const followSeconds = 0.1;

/** A place in the village to connect sounds to. */
export function placeSound(
  context: BaseAudioContext,
  { x, y, z }: Readonly<{ x: number; y: number; z: number }>,
  output: AudioNode
) {
  const panner = context.createPanner();
  panner.refDistance = 0.25;
  panner.rolloffFactor = 1.4;
  panner.positionX.value = x;
  panner.positionY.value = y;
  panner.positionZ.value = z;
  panner.connect(output);
  return panner;
}

/**
 * Where the camera is at an angle of its walk around the village: it faces the
 * tree.
 */
export const earsAt = (angle: number): Ears => ({
  x: -ringDistance(angle) * Math.sin(angle),
  y: cameraHeight,
  z: ringDistance(angle) * Math.cos(angle),
  yaw: angle,
});

/** In the house, with the head turned to a side. */
export const earsInHouse = (head: number): Ears => ({
  ...inHouse,
  yaw: inHouse.yaw + head,
});

/**
 * Moves the listener's ears, `seconds` being the time constant of the way
 * there.
 */
export function moveListener(
  listener: AudioListener,
  { x, y, z, yaw }: Ears,
  time: number,
  seconds: number
) {
  listener.positionX.setTargetAtTime(x, time, seconds);
  listener.positionY.setTargetAtTime(y, time, seconds);
  listener.positionZ.setTargetAtTime(z, time, seconds);
  listener.forwardX.setTargetAtTime(Math.sin(yaw), time, seconds);
  listener.forwardZ.setTargetAtTime(-Math.cos(yaw), time, seconds);
}

/**
 * The highest notes of the chord that lie below the melody, one per singer
 * after the first.
 */
export function harmonyBelow(
  melody: number,
  chord: readonly number[],
  count: number
) {
  const notes: number[] = [];
  for (let midi = melody - 1; notes.length < count; midi--) {
    if (chord.some((note) => (note - midi) % 12 === 0)) notes.push(midi);
  }
  return notes;
}
