import { useState } from 'react';
import { useSafeAreaInsets, View } from 'nitro-ui-renderer';

import { backdrop } from './backdrop';
import { songs } from './game/songs';
import type { Song } from './game/songs';
import { useTap } from './ui/gestures';
import { Label } from './ui/Label';
import { Fly } from './ui/motion';

const titleLines = ['NITRO', 'ELISE'];

interface CardProps {
  title: string;
  subtitle: string;
  /** The gradient's ends, with the glow's colour between them. */
  colors: readonly [from: string, glow: string, to: string];
  onPick: () => void;
}

function Card({ title, subtitle, colors, onPick }: CardProps) {
  const gestures = useTap(onPick);
  return (
    <View
      gestureRecognizers={gestures}
      layout={{
        padding: 18,
        borderWidth: 2,
        flexDirection: 'row',
        alignItems: 'center',
        gap: 12,
      }}
      style={{
        background: {
          type: 'linear-gradient',
          colors: [colors[0], colors[2]],
          start: { x: 0, y: 0 },
          end: { x: 1, y: 1 },
        },
        borderColor: 'rgba(255,255,255,0.7)',
        cornerRadius: 24,
        boxShadow: [
          { offsetX: 0, offsetY: 6, blurRadius: 30, color: colors[1] },
        ],
      }}
    >
      <View layout={{ flex: 1 }}>
        <Label fontSize={24}>{title}</Label>
        <Label
          fontSize={14}
          fontWeight="semibold"
          color="rgba(255,255,255,0.85)"
        >
          {subtitle}
        </Label>
      </View>
      <Label fontSize={26}>▶</Label>
    </View>
  );
}

interface MenuProps {
  onPlay: (song: Song, isAutoplay: boolean) => void;
  /** Null where the globe can't be drawn. */
  onOpenGlobe: (() => void) | null;
}

export default function Menu({ onPlay, onOpenGlobe }: MenuProps) {
  const insets = useSafeAreaInsets();
  const [isAutoplay, setIsAutoplay] = useState(false);
  const autoplayGestures = useTap(() => setIsAutoplay(!isAutoplay));
  return (
    <View
      layout={{
        flex: 1,
        justifyContent: 'space-between',
        paddingHorizontal: 22,
        paddingTop: insets.top + 36,
        paddingBottom: insets.bottom + 20,
      }}
    >
      <View>
        <Label
          fontSize={16}
          fontWeight="semibold"
          color="rgba(255,255,255,0.75)"
          layout={{ marginBottom: 10 }}
        >
          nitro-audio-api
        </Label>
        {titleLines.map((line, row) => (
          <View key={line} layout={{ flexDirection: 'row' }}>
            {line.split('').map((letter, column) => (
              <Fly
                key={column}
                from={{ y: -240, rotate: -50, opacity: 0 }}
                duration={0.9}
                damping={0.5}
                delay={0.07 * (row * 5 + column)}
              >
                <Label fontSize={104} lineHeight={100}>
                  {letter}
                </Label>
              </Fly>
            ))}
          </View>
        ))}
        <Label
          fontSize={16}
          fontWeight="semibold"
          color="rgba(255,255,255,0.75)"
          layout={{ marginTop: 10 }}
        >
          Beethoven, but you are the drop.
        </Label>
      </View>

      <View layout={{ gap: 12 }}>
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
        {onOpenGlobe && (
          <Card
            title="Snow Globe"
            subtitle="A music box you shake"
            colors={['#1f5fae', '#9fd8ff', '#c2384a']}
            onPick={onOpenGlobe}
          />
        )}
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
  );
}
