import { useEffect, useRef, useState } from 'react';
import { useSafeAreaInsets, View } from 'nitro-ui-renderer';

import { useTap } from '../ui/gestures';
import { Label } from '../ui/Label';
import { Fly } from '../ui/motion';
import { globe } from './renderer';
import { MusicBox } from './MusicBox';

/** How hard a tap shakes the globe, 0–1. */
const tapStrength = 0.6;

export default function Globe({ onQuit }: { onQuit: () => void }) {
  const insets = useSafeAreaInsets();
  const box = useRef<MusicBox>(null);
  const [isPlaying, setIsPlaying] = useState(false);

  useEffect(() => {
    const musicBox = new MusicBox({
      onChime: (pitch, delay) => globe?.chime(pitch, delay),
      onSpeed: (speed) => {
        globe?.setSpeed(speed);
        setIsPlaying(speed > 0);
      },
    });
    box.current = musicBox;
    globe?.setOnShake((strength) => musicBox.wind(strength));
    musicBox.start().catch(console.error);
    return () => {
      globe?.setOnShake(undefined);
      musicBox.close();
      box.current = null;
      // The native globe outlives this screen: its key must not still turn on the next visit.
      globe?.setSpeed(0);
    };
  }, []);

  const shakeGestures = useTap(() => {
    globe?.stir(tapStrength);
    box.current?.wind(tapStrength);
  });
  const quitGestures = useTap(onQuit);

  return (
    <View layout={{ flex: 1 }}>
      <View gestureRecognizers={shakeGestures} layout={{ flex: 1 }} />

      <View
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          left: 0,
          right: 0,
          bottom: insets.bottom + 20,
          alignItems: 'center',
          gap: 10,
        }}
      >
        <Fly
          key={isPlaying ? 'playing' : 'stopped'}
          from={{ opacity: isPlaying ? 1 : 0 }}
          to={{ opacity: isPlaying ? 0 : 1 }}
          duration={0.6}
        >
          <Label fontSize={20}>Shake me</Label>
        </Fly>
        <Label
          fontSize={13}
          fontWeight="semibold"
          color="rgba(255,255,255,0.55)"
        >
          nitro-audio-api
        </Label>
      </View>

      <View
        gestureRecognizers={quitGestures}
        layout={{ position: 'absolute', left: 8, top: insets.top, padding: 12 }}
      >
        <Label fontSize={20} color="rgba(255,255,255,0.4)">
          ✕
        </Label>
      </View>
    </View>
  );
}
