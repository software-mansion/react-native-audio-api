import type { InstrumentName, Pattern } from '../../utils/usePlayer';

export interface Instrument {
  color: string;
  /** Ring radius as a share of the outermost ring's. */
  radiusShare: number;
  name: InstrumentName;
}

export interface Preset {
  name: string;
  bpm: number;
  pattern: Pattern[];
}

export interface XYPoint {
  x: number;
  y: number;
}
