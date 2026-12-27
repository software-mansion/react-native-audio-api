import { memo, useEffect, useMemo, useRef, useState } from 'react';
import {
  GestureRecognizerState,
  PanGestureRecognizer,
  useSafeAreaInsets,
  View,
} from 'nitro-ui-renderer';

import { backdrop } from '../backdrop';
import { CloseButton } from '../ui/CloseButton';
import { useLatest, useTap } from '../ui/gestures';
import { Label } from '../ui/Label';
import { useWindowSize } from '../ui/useWindowSize';
import { Swarm } from './Swarm';

const maxVoices = 2000;
const presets = [10, 100, 500, 1000, 2000];
const columns = 20;
const rows = 20;
const voicesPerLight = maxVoices / (columns * rows);
const lightColors = ['#ff5a5f', '#ffd166', '#6ee7a8', '#6ab8ff', '#ffffff'];
/** The audio clock is read in steps of a few milliseconds, so it is never exactly on time. */
const onTimePace = 0.98;

const Light = memo(function Light({
  color,
  isOn,
}: {
  color: string;
  isOn: boolean;
}) {
  return (
    <View
      layout={{ width: 8, height: 8 }}
      style={{
        background: isOn ? color : 'rgba(255,255,255,0.13)',
        cornerRadius: 4,
      }}
    />
  );
});

function Preset({ count, onPick }: { count: number; onPick: () => void }) {
  const gestures = useTap(onPick);
  return (
    <View
      gestureRecognizers={gestures}
      layout={{ flex: 1, paddingVertical: 14, alignItems: 'center' }}
      style={{ background: 'rgba(255,255,255,0.16)', cornerRadius: 18 }}
    >
      <Label fontSize={16}>{`${count}`}</Label>
    </View>
  );
}

export default function Stress({ onQuit }: { onQuit: () => void }) {
  const insets = useSafeAreaInsets();
  const { width } = useWindowSize();
  const swarm = useRef<Swarm>(null);
  const target = useRef(0);
  const dragStart = useRef(0);
  const [count, setCount] = useState(0);
  const [pace, setPace] = useState(1);

  const aimFor = (voices: number) => {
    target.current = Math.round(Math.min(maxVoices, Math.max(1, voices)));
    swarm.current?.setCount(target.current);
    backdrop.setMood(0.2 + (0.8 * target.current) / maxVoices, 0.62, 0);
  };

  useEffect(() => {
    const created = new Swarm(setCount, setPace);
    swarm.current = created;
    created.start().catch(console.error);
    aimFor(presets[0]);
    return () => {
      swarm.current = null;
      created.close();
    };
  }, []);

  const latestDrag = useLatest((recognizer: PanGestureRecognizer, x: number) => {
    if (recognizer.state === GestureRecognizerState.Began) {
      dragStart.current = target.current;
    }
    aimFor(dragStart.current + (x / width) * maxVoices);
  });
  const dragGestures = useMemo(() => {
    const gesture = new PanGestureRecognizer();
    gesture.onPan = (recognizer, view) =>
      latestDrag.current(recognizer, recognizer.translation(view).x);
    return [gesture];
  }, [latestDrag]);
  useEffect(
    () => () => dragGestures.forEach((gesture) => gesture.dispose()),
    [dragGestures]
  );

  const isOnTime = pace >= onTimePace;
  const lit = Math.ceil(count / voicesPerLight);
  return (
    <View layout={{ flex: 1 }}>
      <View
        gestureRecognizers={dragGestures}
        layout={{
          flex: 1,
          justifyContent: 'space-between',
          paddingHorizontal: 22,
          paddingTop: insets.top + 52,
          paddingBottom: insets.bottom + 24,
        }}
      >
        <View>
          <Label fontSize={110} lineHeight={112}>{`${count}`}</Label>
          <Label fontSize={22}>bells ringing at once</Label>
          <Label
            fontSize={16}
            fontWeight="semibold"
            color={isOnTime ? '#8dffb5' : '#ff8d8d'}
            layout={{ marginTop: 8 }}
          >
            {isOnTime
              ? 'Audio on time'
              : `Dropouts: ${Math.round(pace * 100)}% of real time`}
          </Label>
        </View>
        <View layout={{ gap: 8 }}>
          {Array.from({ length: rows }, (_, row) => (
            <View
              key={row}
              layout={{ flexDirection: 'row', justifyContent: 'space-between' }}
            >
              {Array.from({ length: columns }, (__, column) => (
                <Light
                  key={column}
                  color={lightColors[(column * 3 + row * 7) % 5]}
                  isOn={(rows - 1 - row) * columns + column < lit}
                />
              ))}
            </View>
          ))}
        </View>
        <View layout={{ gap: 14 }}>
          <View layout={{ flexDirection: 'row', gap: 8 }}>
            {presets.map((preset) => (
              <Preset
                key={preset}
                count={preset}
                onPick={() => aimFor(preset)}
              />
            ))}
          </View>
          <Label
            fontSize={13}
            fontWeight="semibold"
            textAlign="center"
            color="rgba(255,255,255,0.6)"
          >
            Drag for more · nitro-audio-api
          </Label>
        </View>
      </View>
      <CloseButton onPress={onQuit} />
    </View>
  );
}
