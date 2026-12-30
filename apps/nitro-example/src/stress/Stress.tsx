import { memo, useEffect, useMemo, useRef, useState } from 'react';
import {
  GestureRecognizerState,
  PanGestureRecognizer,
  useSafeAreaInsets,
  View,
} from 'nitro-ui-renderer';

import { CloseButton } from '../ui/CloseButton';
import { colors } from '../ui/colors';
import { useLatest, useTap } from '../ui/gestures';
import { Label } from '../ui/Label';
import { useWindowSize } from '../ui/useWindowSize';
import { Swarm } from './Swarm';

const maxVoices = 2000;
const presets = [10, 100, 500, 1000, 2000];
const columns = 20;
const rows = 20;
const voicesPerLight = maxVoices / (columns * rows);
const lightColors = [
  colors.accent,
  colors.yellow,
  colors.green,
  colors.blue,
  colors.purple,
];
/**
 * The audio clock is read in steps of a few milliseconds, so it is never
 * exactly on time.
 */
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
        background: isOn ? color : colors.track,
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
      style={{ background: colors.surface, cornerRadius: 18 }}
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

  const latestDrag = useLatest(
    (recognizer: PanGestureRecognizer, x: number) => {
      if (recognizer.state === GestureRecognizerState.Began) {
        dragStart.current = target.current;
      }
      aimFor(dragStart.current + (x / width) * maxVoices);
    }
  );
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
    <View layout={{ flex: 1 }} style={{ background: colors.background }}>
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
            color={isOnTime ? colors.green : colors.accent}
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
            color={colors.textMuted}
          >
            Drag for more · nitro-audio-api
          </Label>
        </View>
      </View>
      <CloseButton onPress={onQuit} />
    </View>
  );
}
