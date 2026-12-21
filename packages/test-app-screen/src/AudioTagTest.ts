import { AudioContext } from 'react-native-audio-api';
import { isTestRunInterrupted, sleep } from './interruption';

type StreamSourceNode = NonNullable<
  // @ts-ignore internal function
  ReturnType<AudioContext['context']['createStreamSource']>
>;

const AUDIO_URL =
  'https://docs.swmansion.com/react-native-audio-api/audio/music/example-music-01.mp3';

const ESPRESSIF_STEREO = 'https://dl.espressif.com/dl/audio/gs-16b-2c-44100hz.';

const FORMAT_FIXTURES: { format: string; url: string }[] = [
  ...['mp3', 'wav', 'aac', 'flac', 'ogg', 'opus', 'm4a', 'mp4', 'aiff'].map(
    (format) => ({
      format,
      url: ESPRESSIF_STEREO + format,
    })
  ),
  {
    format: 'aif',
    url: ESPRESSIF_STEREO + 'aiff',
  },
  {
    format: 'caf',
    url: 'https://samples.ffmpeg.org/A-codecs/caf/ComputerData05.caf',
  },
];

export const loadAudioTagSource = async (): Promise<ArrayBuffer> => {
  const response = await fetch(AUDIO_URL);
  return response.arrayBuffer();
};

const createStreamSource = (
  ctx: AudioContext,
  options: {
    source: ArrayBuffer;
    loop?: boolean;
    volume?: number;
    playbackRate?: number;
    preservesPitch?: boolean;
  }
): StreamSourceNode => {
  // @ts-ignore internal function
  const node = ctx.context.createStreamSource(options);
  if (!node) {
    throw new Error(
      'AudioTag test: createStreamSource returned null (FFmpeg build required).'
    );
  }
  // @ts-ignore internal function
  node.connect(ctx.context.destination);
  return node;
};

// Starting the raw node does not resume a suspended context the way the
// wrapped source nodes do, so resume it here.
const play = (ctx: AudioContext, node: StreamSourceNode) => {
  node.start(ctx.currentTime);
  if (ctx.state === 'suspended') {
    ctx.resume();
  }
};

const teardown = (node: StreamSourceNode) => {
  node.pause();
  node.disconnect();
};

export const audioTagBasicTest = async (
  ctx: AudioContext,
  source: ArrayBuffer,
  setInfo: (info: string) => void
) => {
  const node = createStreamSource(ctx, { source, volume: 1 });

  play(ctx, node);
  setInfo('AudioTag basic: playing 5s...');
  await sleep(5000);
  teardown(node);
  await sleep(300);

  setInfo(`AudioTag basic: done. duration=${node.duration.toFixed(2)}s`);
};

export const audioTagPauseResumeTest = async (
  ctx: AudioContext,
  source: ArrayBuffer,
  setInfo: (info: string) => void
) => {
  const node = createStreamSource(ctx, { source, volume: 1 });

  play(ctx, node);
  setInfo('AudioTag pause/resume: playing 3s...');
  await sleep(3000);

  node.pause();
  setInfo('AudioTag pause/resume: paused 1.5s...');
  await sleep(1500);

  play(ctx, node);
  setInfo('AudioTag pause/resume: resumed 3s...');
  await sleep(3000);

  teardown(node);
  await sleep(300);
  setInfo('AudioTag pause/resume: done.');
};

export const audioTagSeekTest = async (
  ctx: AudioContext,
  source: ArrayBuffer,
  setInfo: (info: string) => void
) => {
  const node = createStreamSource(ctx, { source, volume: 1 });

  play(ctx, node);

  await sleep(2000);
  const seconds = 20;
  setInfo(`AudioTag seek: seeking to ${seconds}s, playing 3s...`);
  node.seekToTime(seconds);
  await sleep(3000);

  teardown(node);
  await sleep(300);
  setInfo('AudioTag seek: done.');
};

export const audioTagVolumeTest = async (
  ctx: AudioContext,
  source: ArrayBuffer,
  setInfo: (info: string) => void
) => {
  const node = createStreamSource(ctx, { source, volume: 1 });

  play(ctx, node);

  for (const volume of [1, 0.2]) {
    setInfo(`AudioTag volume: ${volume} (2s)...`);
    node.volume = volume;
    await sleep(2000);
  }

  teardown(node);
  await sleep(300);
  setInfo('AudioTag volume: done.');
};

export const audioTagPlaybackRateTest = async (
  ctx: AudioContext,
  source: ArrayBuffer,
  setInfo: (info: string) => void
) => {
  for (const preservesPitch of [false, true]) {
    for (const rate of [0.5, 2]) {
      setInfo(
        `AudioTag rate: ${rate}x preservesPitch=${preservesPitch} (3s)...`
      );
      const node = createStreamSource(ctx, {
        source,
        volume: 1,
        playbackRate: rate,
        preservesPitch,
      });
      play(ctx, node);
      await sleep(3000);
      teardown(node);
      await sleep(300);
    }
  }

  setInfo('AudioTag rate: done.');
};

export const audioTagLoopTest = async (
  ctx: AudioContext,
  source: ArrayBuffer,
  setInfo: (info: string) => void
) => {
  const node = createStreamSource(ctx, { source, volume: 1, loop: true });
  const playDuration = 12000;
  setInfo(`AudioTag loop: looping for ${playDuration / 1000}s...`);

  play(ctx, node);
  await sleep(playDuration);

  teardown(node);
  await sleep(300);
  setInfo('AudioTag loop: done.');
};

export const audioTagFormatsTest = async (
  ctx: AudioContext,
  setInfo: (info: string) => void
) => {
  for (const { format, url } of FORMAT_FIXTURES) {
    setInfo(`AudioTag formats: loading ${format}...`);

    try {
      const response = await fetch(url, {
        headers: {
          'User-Agent':
            'Mozilla/5.0 (Android; Mobile; rv:122.0) Gecko/122.0 Firefox/122.0',
        },
      });
      const arrayBuffer = await response.arrayBuffer();

      const node = createStreamSource(ctx, { source: arrayBuffer, volume: 1 });
      setInfo(
        `AudioTag formats: playing ${format} (duration=${node.duration.toFixed(2)}s)...`
      );
      play(ctx, node);
      await sleep(4000);
      teardown(node);
      await sleep(300);
    } catch (error) {
      if (isTestRunInterrupted()) {
        throw error;
      }
      setInfo(`AudioTag formats: error playing ${format} - ${String(error)}`);
      await sleep(1500);
    }
  }

  setInfo('AudioTag formats: done.');
};
