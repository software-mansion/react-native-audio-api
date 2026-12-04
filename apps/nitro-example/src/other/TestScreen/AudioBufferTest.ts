import { AudioContext, AudioBuffer } from 'nitro-audio-api';
import { PCM_DATA } from '../../../../../packages/test-app-screen/src/constants';
import { isTestRunInterrupted, sleep } from './interruption';

const ESPRESSIF_STEREO = 'https://dl.espressif.com/dl/audio/gs-16b-2c-44100hz.';

type FormatFixture = {
  format: string;
  url: string;
  expectedDuration: number;
  expectedChannels: number;
};

// Newly supported OS-path containers: aif/aiff (same AIFF bytes) and caf.
const FORMAT_FIXTURES: FormatFixture[] = [
  ...['mp3', 'wav', 'aac', 'flac', 'ogg', 'opus', 'm4a', 'mp4', 'aiff'].map(
    (format) => ({
      format,
      url: ESPRESSIF_STEREO + format,
      expectedDuration: 16,
      expectedChannels: 2,
    })
  ),
  {
    // Same AIFF bytes as `.aiff` (Espressif has no `.aif` URL); decode is magic-based.
    format: 'aif',
    url: ESPRESSIF_STEREO + 'aiff',
    expectedDuration: 16,
    expectedChannels: 2,
  },
  {
    format: 'caf',
    url: 'https://samples.ffmpeg.org/A-codecs/caf/ComputerData05.caf',
    expectedDuration: 0.51,
    expectedChannels: 2,
  },
];

const CHANNELS_MAP: Map<number, string> = new Map([
  [1, 'https://dl.espressif.com/dl/audio/gs-16b-1c-44100hz.mp3'],
  [2, 'https://dl.espressif.com/dl/audio/gs-16b-2c-44100hz.mp3'],
  [
    4,
    'https://www.mmsp.ece.mcgill.ca/Documents/AudioFormats/WAVE/Samples/SoundCardAttrition/drmapan.wav',
  ],
  [
    6,
    'https://www.mmsp.ece.mcgill.ca/Documents/AudioFormats/WAVE/Samples/Microsoft/6_Channel_ID.wav',
  ],
]);

const DURATIONS_MAP: Map<number, number> = new Map([
  [1, 16],
  [2, 16],
  [4, 4.78],
  [6, 5.84],
]);

export const audioBufferFormatsTest = async (
  audioContextRef: React.RefObject<AudioContext | null>,
  setTestingInfo: (value: React.SetStateAction<string>) => void
) => {
  const buffers: { format: string; buffer: AudioBuffer }[] = [];
  for (const fixture of FORMAT_FIXTURES) {
    const { format, url, expectedDuration, expectedChannels } = fixture;
    setTestingInfo(`Loading audio buffer: ${format}`);
    await fetch(url, {
      headers: {
        'User-Agent':
          'Mozilla/5.0 (Android; Mobile; rv:122.0) Gecko/122.0 Firefox/122.0',
      },
    })
      .then((response) => response.arrayBuffer())
      .then(async (arrayBuffer) => {
        try {
          const audioBuffer =
            await audioContextRef.current!.decodeAudioData(arrayBuffer);
          console.log(`Decoded ${format} buffer:`, audioBuffer);
          if (Math.abs(audioBuffer.duration - expectedDuration) > 0.3) {
            throw new Error(
              `Unexpected buffer duration: ${audioBuffer.duration}`
            );
          }
          if (audioBuffer.numberOfChannels !== expectedChannels) {
            throw new Error(
              `Unexpected number of channels: ${audioBuffer.numberOfChannels}`
            );
          }
          buffers.push({ format, buffer: audioBuffer });
        } catch (error) {
          if (isTestRunInterrupted()) {
            throw error;
          }
          setTestingInfo(
            `Error decoding audio buffer: ${format} - ${String(error)}`
          );
        }
      });
  }
  for (let i = 0; i < buffers.length; i++) {
    setTestingInfo(`Playing ${buffers[i].format} buffer`);
    const bufferSource = audioContextRef.current!.createBufferSource();
    bufferSource.buffer = buffers[i].buffer;
    bufferSource.connect(audioContextRef.current!.destination);
    bufferSource.start();
    await sleep(4000);
    if (i === buffers.length - 1) {
      bufferSource.onended = () => {
        setTestingInfo('Audio buffer test completed.');
      };
    }
    bufferSource.stop();
  }
};

export const audioBufferChannelsTest = async (
  audioContextRef: React.RefObject<AudioContext | null>,
  setTestingInfo: (value: React.SetStateAction<string>) => void
) => {
  const lastChannelCount = Math.max(...CHANNELS_MAP.keys());
  for (const [channels, url] of CHANNELS_MAP) {
    console.log(`Testing audio buffer with ${channels} channels`);
    const expectedDuration = DURATIONS_MAP.get(channels)!;
    setTestingInfo(`Loading audio buffer with ${channels} channels`);
    await fetch(url, {
      headers: {
        'User-Agent':
          'Mozilla/5.0 (Android; Mobile; rv:122.0) Gecko/122.0 Firefox/122.0',
      },
    })
      .then((response) => response.arrayBuffer())
      .then(async (arrayBuffer) => {
        try {
          const audioBuffer =
            await audioContextRef.current!.decodeAudioData(arrayBuffer);
          console.log(`Decoded buffer with ${channels} channels:`, audioBuffer);
          if (Math.abs(audioBuffer.duration - expectedDuration) > 0.3) {
            throw new Error(
              `Unexpected buffer duration: ${audioBuffer.duration}`
            );
          }
          if (audioBuffer.numberOfChannels !== channels) {
            throw new Error(
              `Unexpected number of channels: ${audioBuffer.numberOfChannels}`
            );
          } else {
            setTestingInfo(`Playing buffer with ${channels} channels`);
            const bufferSource = audioContextRef.current!.createBufferSource();
            bufferSource.buffer = audioBuffer;
            bufferSource.connect(audioContextRef.current!.destination);
            bufferSource.start();
            await sleep(4000);
            if (channels === lastChannelCount) {
              bufferSource.onended = () => {
                setTestingInfo('Audio buffer channels test completed.');
              };
            }
            bufferSource.stop();
          }
        } catch (error) {
          if (isTestRunInterrupted()) {
            throw error;
          }
          setTestingInfo(
            `Error decoding audio buffer with ${channels} channels - ${String(error)}`
          );
        }
      });
  }
};

export const audioBufferBase64Test = async (
  audioContextRef: React.RefObject<AudioContext | null>,
  setTestingInfo: (value: React.SetStateAction<string>) => void
) => {
  const audioBuffer = await audioContextRef.current!.decodePCMInBase64(
    PCM_DATA,
    48000,
    1,
    true
  );
  const bufferSource = audioContextRef.current!.createBufferSource();
  bufferSource.buffer = audioBuffer;
  bufferSource.connect(audioContextRef.current!.destination);
  bufferSource.start();
  bufferSource.stop(audioContextRef.current!.currentTime + 5);
  setTestingInfo('Playing audio buffer decoded from Base64 PCM data');
  await sleep(5000);
  setTestingInfo('Audio buffer Base64 test completed.');
};
