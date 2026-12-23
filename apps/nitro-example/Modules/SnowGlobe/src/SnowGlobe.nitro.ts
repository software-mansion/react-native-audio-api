import { Android, iOS } from 'nitro-core';
import type { HybridObject } from 'nitro-core';

export * from '#nitro/SnowGlobe';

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
  /** How fast the winding key turns: 0 is stopped, 1 is the tune's tempo. */
  setSpeed(speed: number): void;
  /**
   * Hears the phone being shaken, with a strength of 0–1, at most ten times a
   * second. The snow has already moved: don't answer with `stir`.
   */
  setOnShake(listener: ((strength: number) => void) | undefined): void;
}
