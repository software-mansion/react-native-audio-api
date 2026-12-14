import { Platform } from 'react-native';
import {
  AudioBuffer,
  AudioContext,
  FileFormat,
  FilePreset,
  concatAudioFiles,
  decodeAudioData,
  encodeAudioData,
  getAudioDuration,
} from 'react-native-audio-api';
import { ENCODABLE_FORMATS } from './RecorderTest';
import { TestInterruptedError, isTestRunInterrupted } from './interruption';

// Encodes a tone per channel in every format this platform writes, at 1 to 8
// channels (16 and 32 too where the format holds them) and from two input rates, decodes the file back and
// checks that each tone lands in its own channel, and that lossless files come
// back whole. Then checks that every path-taking API accepts both `file://` URIs
// and plain paths. The platform encoders (AVFoundation, MediaCodec) and decoders
// only run on a device.

const FILE_SAMPLE_RATE = 48000;
/** The file's own rate, then one the encoder has to convert from. */
const INPUT_SAMPLE_RATES = [48000, 44100];
const DURATION_SECONDS = 1;
const AMPLITUDE = 0.3;
/** ADTS has no encoder-delay field, so its decoded length keeps AAC priming. */
const DURATION_TOLERANCE_SECONDS = 0.1;

const UNCOMPRESSED_FORMATS = [
  FileFormat.Wav,
  FileFormat.Caf,
  FileFormat.Aiff,
  FileFormat.Ulaw,
  FileFormat.Alaw,
];

/**
 * Channel counts to try: 1 to 8, as far as ADTS (6) goes, then 16 and 32 for
 * uncompressed formats, whose channels past 7.1 name no speakers.
 */
const channelCountsOf = (format: FileFormat) => {
  const speakerLayouts = format === FileFormat.Adts ? 6 : 8;
  const counts = Array.from({ length: speakerLayouts }, (_, i) => i + 1);
  return UNCOMPRESSED_FORMATS.includes(format) ? [...counts, 16, 32] : counts;
};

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

/** What the encoders say when they refuse a `mustRefuse` layout. */
const LAYOUT_REFUSAL = /channel layout with the input's speakers/;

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

const LOSSLESS_FORMATS = [
  FileFormat.Wav,
  FileFormat.Flac,
  FileFormat.Caf,
  FileFormat.Aiff,
  FileFormat.Alac,
];

/**
 * Samples where a tone's curve breaks: its second difference exceeds what a
 * clean sine of `frequency` allows (with a floor for quantization noise). Skips
 * the first and last 50 ms, where the resampler's edges are.
 */
const countBreaks = (
  samples: Float32Array,
  frequency: number,
  sampleRate: number
) => {
  const step = (2 * Math.PI * frequency) / sampleRate;
  const limit = Math.max(AMPLITUDE * step * step * 1.5, 1e-3);
  const edge = Math.round(sampleRate * 0.05);
  let breaks = 0;
  for (let i = edge; i + 2 < samples.length - edge; i++) {
    if (Math.abs(samples[i + 2] - 2 * samples[i + 1] + samples[i]) > limit) {
      breaks++;
    }
  }
  return breaks;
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
      return LAYOUT_REFUSAL.test(reason)
        ? { kind: 'pass' }
        : { kind: 'fail', reason: `encode: ${reason}` };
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

  // Lossless files must come back whole: exactly the input's length, and each
  // tone without a break (a resampler that mishandles block boundaries clicks
  // there).
  if (LOSSLESS_FORMATS.includes(format)) {
    const wantLength = Math.round(DURATION_SECONDS * decoded.sampleRate);
    if (Math.abs(decoded.length - wantLength) > 1) {
      return {
        kind: 'fail',
        reason: `decoded ${decoded.length} frames, want ${wantLength}`,
      };
    }
    for (let channel = 0; channel < channels; channel++) {
      const breaks = countBreaks(
        decoded.getChannelData(channel),
        toneOf(channels, channel),
        decoded.sampleRate
      );
      if (breaks > 0) {
        return {
          kind: 'fail',
          reason: `${breaks} breaks in channel ${channel}`,
        };
      }
    }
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

interface SuiteResult {
  cases: number;
  failures: string[];
  refusals: string[];
}

const runChannelCases = async (
  ctx: AudioContext,
  setInfo: (info: string) => void
): Promise<SuiteResult> => {
  const failures: string[] = [];
  const refusals: string[] = [];
  let cases = 0;

  for (const format of ENCODABLE_FORMATS) {
    for (const channels of channelCountsOf(format)) {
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
        console.log(`[encoder] ${name}: ${outcome.kind}`, outcome);
      }
    }
  }
  return { cases, failures, refusals };
};

/**
 * `file://` URIs are percent-decoded, plain paths used as given, by every API
 * that takes a path. A space and a literal `%20` in the name tell them apart.
 */
const runPathCases = async (
  setInfo: (info: string) => void
): Promise<SuiteResult> => {
  const failures: string[] = [];
  const names = ['take one', 'lit%20name'];
  for (const fileName of names) {
    if (isTestRunInterrupted()) {
      throw new TestInterruptedError();
    }
    setInfo(`Encoder paths: "${fileName}"...`);
    try {
      const silence = new AudioBuffer({
        length: FILE_SAMPLE_RATE,
        numberOfChannels: 1,
        sampleRate: FILE_SAMPLE_RATE,
      });
      const { path: uri } = await encodeAudioData(silence, {
        format: FileFormat.Wav,
        subDirectory: 'EncoderPaths',
        fileName,
      });
      const plain = decodeURIComponent(uri.slice('file://'.length));
      for (const input of [uri, plain]) {
        const decoded = await decodeAudioData(input);
        if (decoded.length !== FILE_SAMPLE_RATE) {
          throw new Error(`decode ${input}: ${decoded.length} frames`);
        }
        const duration = await getAudioDuration(input);
        if (Math.abs(duration - 1) > 0.01) {
          throw new Error(`duration ${input}: ${duration} s`);
        }
      }
      const joined = plain.replace(/\.wav$/, '_joined.wav');
      await concatAudioFiles([uri, plain], joined);
      const joinedDuration = await getAudioDuration(joined);
      if (Math.abs(joinedDuration - 2) > 0.01) {
        throw new Error(`concat: ${joinedDuration} s`);
      }
      console.log(`[encoder] paths "${fileName}": pass`);
    } catch (error) {
      const reason = error instanceof Error ? error.message : String(error);
      failures.push(`paths "${fileName}": ${reason}`);
      console.log(`[encoder] paths "${fileName}": fail ${reason}`);
    }
  }
  return { cases: names.length, failures, refusals: [] };
};

/** The channel cases, then the path cases, summed up in one report. */
export const encoderTest = async (
  ctx: AudioContext,
  setInfo: (info: string) => void
) => {
  const channelCases = await runChannelCases(ctx, setInfo);
  const pathCases = await runPathCases(setInfo);
  const failures = [...channelCases.failures, ...pathCases.failures];
  const refusals = channelCases.refusals;

  setInfo(
    [
      `Encoder ${failures.length === 0 ? 'passed' : 'failed'} on ${Platform.OS}: ${channelCases.cases + pathCases.cases} cases, ${failures.length} failed, ${refusals.length} refused by the device`,
      ...failures,
      ...(refusals.length > 0 ? [`Refused: ${refusals.join(', ')}`] : []),
    ].join('\n')
  );
};
