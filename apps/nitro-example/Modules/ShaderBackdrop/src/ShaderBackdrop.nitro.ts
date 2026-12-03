import { Android, iOS } from 'nitro-core';
import type { HybridObject } from 'nitro-core';

export * from '#nitro/ShaderBackdrop';

/**
 * A full-screen animated shader drawn behind the app's root view. It animates
 * by itself; the app only reports what happens in the music and the game.
 * Positions are fractions of the screen.
 */
@iOS({
  language: 'swift',
  implementation: { className: 'HybridShaderBackdrop' },
})
@Android({
  language: 'kotlin',
  implementation: { className: 'HybridShaderBackdrop' },
})
export declare class ShaderBackdrop extends HybridObject {
  public constructor();
  /**
   * Shows the shader. Call it again when a screen opens: navigation gives each
   * one a solid background, which this clears.
   */
  attach(): void;
  detach(): void;
  /** A beat: a flash that decays within a few frames. */
  pulse(strength: number): void;
  /** A shock wave that bends the image as it spreads from a point. */
  ripple(x: number, y: number, strength: number): void;
  /**
   * Where the look drifts to: brightness (0–1), palette rotation (0–1), drained
   * colour (0–1).
   */
  setMood(energy: number, hue: number, gloom: number): void;
}
