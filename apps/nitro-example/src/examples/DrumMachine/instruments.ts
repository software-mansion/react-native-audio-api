import { colors } from '../../styles';
import type { Instrument } from './types';

const HiHat: Instrument = {
  name: 'hi-hat',
  color: colors.yellow,
  radiusShare: 1,
};

const Clap: Instrument = {
  name: 'clap',
  color: colors.green,
  radiusShare: 0.8,
};

const Kick: Instrument = {
  name: 'kick',
  color: colors.blue,
  radiusShare: 0.6,
};

const instruments: Array<Instrument> = [HiHat, Clap, Kick];

export default instruments;
