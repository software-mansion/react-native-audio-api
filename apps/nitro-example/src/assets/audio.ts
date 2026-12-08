/**
 * The example app's audio files. NitroUI's bundler packages images and fonts
 * but not audio, so they are streamed from the repository, where the React
 * Native example app bundles them (`apps/common-app/src`). Pass a URL to
 * `decodeAudioData`.
 */
const commonAppSources =
  'https://raw.githubusercontent.com/software-mansion/react-native-audio-api/main/apps/common-app/src';

const remote = (path: string) => `${commonAppSources}/${path}`;

export const voiceSample = remote(
  'examples/AudioPlayback/voice-sample-landing.mp3'
);

export const convolverTrack = remote('examples/ConvolverIR/track.mp3');
export const impulseResponse = remote('examples/ConvolverIR/ir.wav');

export const hiHatSample = remote('examples/DrumMachine/samples/hi-hat.wav');
export const kickSample = remote('examples/DrumMachine/samples/kick.wav');
export const snareSample = remote('examples/DrumMachine/samples/snare.wav');

export const crossfadeTracks = [
  remote('demos/Crossfade/tracks/track1.mp3'),
  remote('demos/Crossfade/tracks/track2.mp3'),
  remote('demos/Crossfade/tracks/track3.mp3'),
  remote('demos/Crossfade/tracks/track4.mp3'),
] as const;
