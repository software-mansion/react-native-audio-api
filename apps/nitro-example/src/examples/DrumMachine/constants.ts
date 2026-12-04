import type { Instrument, XYPoint } from './types';

const padding = 24;

export const numBeats = 16;

export const buttonRadius = 8;
export const inactiveStepRadius = 5;

/** Sizes of the sequencer that follow the screen, in points. */
export interface SequencerGeometry {
  /** Side of the square the sequencer is drawn in. */
  size: number;
  maxSize: number;
  /** Radius of the disc holding the tempo readout, inside the innermost ring. */
  centerDiscRadius: number;
  cPoint: XYPoint;
}

/** `size` is the shorter side of the screen. */
export function getSequencerGeometry(size: number): SequencerGeometry {
  const maxSize = size - padding * 2;

  return {
    size,
    maxSize,
    centerDiscRadius: (maxSize / 2) * 0.42,
    cPoint: { x: size / 2, y: size / 2 },
  };
}

export function getRingRadius(
  geometry: SequencerGeometry,
  instrument: Instrument
) {
  return (geometry.maxSize / 2) * instrument.radiusShare;
}
