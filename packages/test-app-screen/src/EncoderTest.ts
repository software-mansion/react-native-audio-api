import { Platform } from 'react-native';
import {
  AudioContext,
  FileFormat,
  FilePreset,
  encodeAudioData,
} from 'react-native-audio-api';
import { ENCODABLE_FORMATS } from './RecorderTest';
import { TestInterruptedError, isTestRunInterrupted } from './interruption';

// Encodes a tone per channel in every format this platform writes, at 1 to the
// format's maximum channels and from two input rates, decodes the file back
// and checks that each tone lands in its own channel. The platform encoders
// (AVFoundation, MediaCodec) and decoders only run on a device.

const FILE_SAMPLE_RATE = 48000;
/** The file's own rate, then one the encoder has to convert from. */
const INPUT_SAMPLE_RATES = [48000, 44100];
const DURATION_SECONDS = 1;
const AMPLITUDE = 0.3;
/** ADTS has no encoder-delay field, so its decoded length keeps AAC priming. */
const DURATION_TOLERANCE_SECONDS = 0.1;

/** ADTS headers stop at 6 channels; every other format holds 8. */
const maxChannelsOf = (format: FileFormat) =>
  format === FileFormat.Adts ? 6 : 8;

/**
 * Layouts the encoder must refuse because the codec has no layout with the
 * input's speakers: ALAC's own 4 and 8 channels, and on Android the AAC channel
 * configurations, which MediaCodec writes without a layout of its own.
 */
const mustRefuse = (format: FileFormat, channels: number) =>
  (format === FileFormat.Alac && (channels === 4 || channels === 8)) ||
  (Platform.OS === 'android' &&
    (format === FileFormat.M4A || format === FileFormat.Adts) &&
    [4, 7, 8].includes(channels));

/**
 * What AndroidEncoder says when the device's codec refuses a layout, or the
 * device has no encoder for the format at all.
 */
const DEVICE_REFUSAL = /encoder does not accept|No system encoder available/;

/**
 * A tone per channel in WAVE order. Codecs band-limit the LFE channel of 5.1
 * and up (index 3), so it gets a low one.
 */
const toneOf = (channels: number, channel: number) =>
  channels >= 6 && channel === 3 ? 60 : 500 * (channel + 1);

/** Goertzel power of `frequency` over `samples`. */
const powerAt = (
  samples: Float32Array,
  frequency: number,
  sampleRate: number
) => {
  const coefficient = 2 * Math.cos((2 * Math.PI * frequency) / sampleRate);
  let previous = 0;
  let beforePrevious = 0;
  for (let i = 0; i < samples.length; i++) {
    const current = samples[i] + coefficient * previous - beforePrevious;
    beforePrevious = previous;
    previous = current;
  }
  return (
    previous * previous +
    beforePrevious * beforePrevious -
    coefficient * previous * beforePrevious
  );
};

/** The input channel whose tone dominates `samples`; -1 when it is silent. */
const dominantTone = (
  samples: Float32Array,
  channels: number,
  sampleRate: number
) => {
  // A full-amplitude tone has power (AMPLITUDE * n / 2)^2; demand a quarter of it.
  let bestPower = ((AMPLITUDE * samples.length) / 4) ** 2;
  let best = -1;
  for (let channel = 0; channel < channels; channel++) {
    const power = powerAt(samples, toneOf(channels, channel), sampleRate);
    if (power > bestPower) {
      bestPower = power;
      best = channel;
    }
  }
  return best;
};

type Outcome =
  | { kind: 'pass' }
  | { kind: 'fail'; reason: string }
  | { kind: 'refused'; reason: string };

const runCase = async (
  ctx: AudioContext,
  format: FileFormat,
  channels: number,
  inputRate: number
): Promise<Outcome> => {
  const input = ctx.createBuffer(
    channels,
    inputRate * DURATION_SECONDS,
    inputRate
  );
  for (let channel = 0; channel < channels; channel++) {
    const frequency = toneOf(channels, channel);
    const samples = new Float32Array(input.length);
    for (let i = 0; i < samples.length; i++) {
      samples[i] =
        AMPLITUDE * Math.sin((2 * Math.PI * frequency * i) / inputRate);
    }
    input.copyToChannel(samples, channel);
  }

  let path: string;
  try {
    ({ path } = await encodeAudioData(input, {
      format,
      channelCount: channels,
      preset: { ...FilePreset.High, sampleRate: FILE_SAMPLE_RATE },
      fileName: `encoder-test-${FileFormat[format]}-${channels}-${inputRate}`,
    }));
  } catch (error) {
    const reason = String(error);
    if (mustRefuse(format, channels)) {
      return { kind: 'pass' };
    }
    return DEVICE_REFUSAL.test(reason)
      ? { kind: 'refused', reason }
      : { kind: 'fail', reason: `encode: ${reason}` };
  }
  if (mustRefuse(format, channels)) {
    return { kind: 'fail', reason: 'encoded a layout it must refuse' };
  }

  const decoded = await ctx.decodeAudioData(path);
  if (decoded.numberOfChannels !== channels) {
    return {
      kind: 'fail',
      reason: `decoded ${decoded.numberOfChannels} channels`,
    };
  }
  if (
    Math.abs(decoded.duration - DURATION_SECONDS) > DURATION_TOLERANCE_SECONDS
  ) {
    return {
      kind: 'fail',
      reason: `decoded ${decoded.duration.toFixed(3)} s`,
    };
  }

  // Half a second from the middle, clear of the codec's start and end.
  const start = Math.round(decoded.sampleRate * 0.25);
  const length = Math.round(decoded.sampleRate * 0.5);
  const order: number[] = [];
  for (let channel = 0; channel < channels; channel++) {
    const window = decoded
      .getChannelData(channel)
      .subarray(start, start + length);
    order.push(dominantTone(window, channels, decoded.sampleRate));
  }
  const inOrder = order.every((source, channel) => source === channel);
  return inOrder
    ? { kind: 'pass' }
    : { kind: 'fail', reason: `channel order ${order.join(' ')}` };
};

export const encoderChannelsTest = async (
  ctx: AudioContext,
  setInfo: (info: string) => void
) => {
  const failures: string[] = [];
  const refusals: string[] = [];
  let cases = 0;

  for (const format of ENCODABLE_FORMATS) {
    for (let channels = 1; channels <= maxChannelsOf(format); channels++) {
      for (const inputRate of INPUT_SAMPLE_RATES) {
        if (isTestRunInterrupted()) {
          throw new TestInterruptedError();
        }
        const name = `${FileFormat[format]} ${channels}ch ${inputRate / 1000}k`;
        setInfo(`Encoder channels: ${name}...`);
        cases++;
        let outcome: Outcome;
        try {
          outcome = await runCase(ctx, format, channels, inputRate);
        } catch (error) {
          outcome = { kind: 'fail', reason: String(error) };
        }
        if (outcome.kind === 'fail') {
          failures.push(`${name}: ${outcome.reason}`);
        } else if (outcome.kind === 'refused') {
          refusals.push(name);
        }
        console.log(`[encoder-channels] ${name}: ${outcome.kind}`, outcome);
      }
    }
  }

  const summary = [
    `Encoder channels ${failures.length === 0 ? 'passed' : 'failed'} on ${Platform.OS}: ${cases} cases, ${failures.length} failed, ${refusals.length} refused by the device`,
    ...failures,
    ...(refusals.length > 0 ? [`Refused: ${refusals.join(', ')}`] : []),
  ];
  setInfo(summary.join('\n'));
};
