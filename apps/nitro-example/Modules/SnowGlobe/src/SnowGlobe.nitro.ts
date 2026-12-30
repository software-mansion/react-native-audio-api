import { Android, iOS } from 'nitro-core';
import type { HybridObject } from 'nitro-core';

export * from '#nitro/SnowGlobe';

/** What can be touched in the village. `snow` is everything else. */
export type VillagePart = 'church' | 'door' | 'sky' | 'snow';

/** Where in the village a rocket bursts: one unit is the globe's radius. */
export interface Burst {
  x: number;
  y: number;
  z: number;
}

/** A place in the view: 0–1 from the top left. */
export interface SkyPlace {
  x: number;
  y: number;
}

/**
 * A full-screen 3D snow globe with a music box in its base, drawn behind the
 * app's root view. The snow follows the phone's motion by itself; the app
 * reports what the music does.
 */
@iOS({
  language: 'swift',
  implementation: { className: 'HybridSnowGlobe' },
})
@Android({
  language: 'kotlin',
  implementation: { className: 'HybridSnowGlobe' },
})
export declare class SnowGlobe extends HybridObject {
  public constructor();
  /**
   * Shows the globe and starts the motion sensors. Call it again when its
   * screen opens: navigation gives each one a solid background, which this
   * clears.
   */
  attach(): void;
  /** Removes the globe and stops the motion sensors. */
  detach(): void;
  /** Whirls the snow up like a shake of this strength (0–1). */
  stir(strength: number): void;
  /**
   * A note of the tune: lights a window of the village `delay` seconds from
   * now. Pitch goes from the tune's lowest note (0) to its highest (1).
   */
  chime(pitch: number, delay: number): void;
  /**
   * A note of the melody, `delay` seconds from now: a light runs up the trees
   * and the carollers sing it.
   */
  sing(delay: number): void;
  /** The church's bell strikes, `delay` seconds from now. */
  toll(delay: number): void;
  /** How fast the winding key turns: 0 is stopped, 1 is the tune's tempo. */
  setSpeed(speed: number): void;
  /**
   * Flies the camera through the glass into the village, or back out. The
   * village stops turning while the camera is inside.
   */
  setInside(isInside: boolean): void;
  /**
   * Walks the camera around the village to this angle, in radians. It always
   * faces the tree; 0 is the side of the winding key.
   */
  look(angle: number): void;
  /**
   * Opens the red house's door and walks in, or back to where the camera stood.
   * Only from inside the globe.
   */
  setIndoors(isIndoors: boolean): void;
  /** Looks to the side in the house, in radians from the fireplace. */
  turnHead(angle: number): void;
  /**
   * Shakes the snow off the church's roof, where it slowly gathers again. It
   * comes down in pieces, differently each time: returns when each goes over
   * the edge, in seconds from now. Empty when there was not enough to fall.
   */
  shakeRoof(): number[];
  /**
   * Sends up a rocket that bursts `delay` seconds from now, after a climb of
   * 1.2. It bursts at this place, or where the last touch was.
   */
  launch(delay: number, place?: SkyPlace): Burst;
  /** Frames the GPU finished in the last second: at most 60. */
  framesPerSecond(): number;
  /**
   * What the last touch on the screen was on. The app asks when one of its own
   * views was tapped, because taps don't say where they were.
   */
  touchedPart(): VillagePart;
  /**
   * Hears the phone being shaken, with a strength of 0–1, at most ten times a
   * second. The snow has already moved: don't answer with `stir`.
   */
  setOnShake(listener: ((strength: number) => void) | undefined): void;
}
