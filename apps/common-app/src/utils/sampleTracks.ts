/** Bundled tracks for screens that let you pick what to play or process. */
export const sampleTracks = {
  'Music sample': require('../demos/Crossfade/tracks/track1.mp3'),
  'Voice sample': require('../examples/AudioPlayback/voice-sample-landing.mp3'),
};

export type SampleTrackName = keyof typeof sampleTracks;

export const sampleTrackNames = Object.keys(sampleTracks) as SampleTrackName[];
