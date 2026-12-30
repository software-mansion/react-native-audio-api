import { useState } from 'react';
import { useSafeAreaInsets, View } from 'nitro-ui-renderer';

import { backdrop } from './backdrop';
import { songs } from './game/songs';
import type { Song } from './game/songs';
import { Card } from './ui/Card';
import { CloseButton } from './ui/CloseButton';
import { useTap } from './ui/gestures';
import { Label } from './ui/Label';
import { Title } from './ui/Title';

interface MenuProps {
  onPlay: (song: Song, isAutoplay: boolean) => void;
  onQuit: () => void;
}

/** Nitro Elise's songs. */
export default function Menu({ onPlay, onQuit }: MenuProps) {
  const insets = useSafeAreaInsets();
  const [isAutoplay, setIsAutoplay] = useState(false);
  const autoplayGestures = useTap(() => setIsAutoplay(!isAutoplay));
  return (
    <View layout={{ flex: 1 }}>
      <View
        layout={{
          flex: 1,
          justifyContent: 'space-between',
          paddingHorizontal: 22,
          paddingTop: insets.top + 52,
          paddingBottom: insets.bottom + 20,
        }}
      >
        <Title
          lines={['NITRO', 'ELISE']}
          tagline="Beethoven, but you are the drop."
        />
        <View layout={{ gap: 16 }}>
          {songs.map((song) => (
            <Card
              key={song.id}
              title={song.remix}
              subtitle={`${song.title} · ${song.bpm} BPM`}
              colors={[song.colors[0], song.colors[1], song.colors[2]]}
              onPick={() => {
                backdrop.ripple(0.5, 0.7, 1.4);
                onPlay(song, isAutoplay);
              }}
            />
          ))}
          <View
            gestureRecognizers={autoplayGestures}
            layout={{ padding: 10, alignItems: 'center' }}
          >
            <Label
              fontSize={14}
              color={isAutoplay ? '#ffffff' : 'rgba(255,255,255,0.5)'}
            >
              {isAutoplay ? 'AUTOPLAY ON' : 'AUTOPLAY OFF'}
            </Label>
          </View>
        </View>
      </View>
      <CloseButton onPress={onQuit} />
    </View>
  );
}
