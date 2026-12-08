import type { ComponentProps } from 'react';
import type { Image } from 'nitro-ui-renderer';

import cover1 from '../../../../common-app/src/demos/Crossfade/images/image_1.jpeg';
import cover2 from '../../../../common-app/src/demos/Crossfade/images/image_2.jpg';
import cover3 from '../../../../common-app/src/demos/Crossfade/images/image_3.jpg';
import cover4 from '../../../../common-app/src/demos/Crossfade/images/image_4.jpg';
import cover5 from '../../../../common-app/src/demos/Crossfade/images/image_5.jpg';
import cover6 from '../../../../common-app/src/demos/Crossfade/images/image_6.jpg';
import { crossfadeTracks } from '../../assets/audio';

/** What `<Image image>` draws: a bundled image. */
export type Cover = NonNullable<ComponentProps<typeof Image>['image']>;

export interface Track {
  title: string;
  artist: string;
  cover: Cover;
  /** A URL: NitroUI's bundler packages no audio. */
  audio: string;
  /**
   * Gain that brings the track to about -14 LUFS (integrated loudness measured
   * with ffmpeg's ebur128 filter), so a crossfade doesn't jump in volume.
   */
  levelDb: number;
}

const docsMusic =
  'https://docs.swmansion.com/react-native-audio-api/audio/music';

/**
 * Cover 6 is generated abstract art. Tracks 3 and 4 carry no tags, so their
 * titles are descriptive. The last two are the docs' example music.
 */
export const TRACKS: Track[] = [
  {
    title: 'Up-Beat',
    artist: 'Lo-Fi Boy',
    cover: cover1,
    audio: crossfadeTracks[0],
    levelDb: -5.8,
  },
  {
    title: 'Chill',
    artist: 'Lo-Fi Boy',
    cover: cover2,
    audio: crossfadeTracks[1],
    levelDb: -1.5,
  },
  {
    title: 'Daybreak',
    artist: 'Unknown artist',
    cover: cover3,
    audio: crossfadeTracks[2],
    levelDb: 2.0,
  },
  {
    title: 'Drift',
    artist: 'Unknown artist',
    cover: cover4,
    audio: crossfadeTracks[3],
    levelDb: 0.7,
  },
  {
    title: 'Swimming Pool Ketchup',
    artist: 'Jimit',
    cover: cover5,
    audio: `${docsMusic}/example-music-05.mp3`,
    levelDb: -2.6,
  },
  {
    title: 'Pass the Mayo',
    artist: 'Amit Katzengold',
    cover: cover6,
    audio: `${docsMusic}/pass-the-mayo.mp3`,
    levelDb: -1.3,
  },
];
