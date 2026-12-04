import { useEffect, useState } from 'react';
import type { FC } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { colors } from '../../styles';
import type ClockSync from './ClockSync';
import type { Transport } from './protocol';

interface CountInProps {
  transport: Transport | undefined;
  clockSync: ClockSync;
  accent: string;
}

const TICK_MS = 50;

/** Counts down the seconds to a start every phone heard about, over the roll. */
const CountIn: FC<CountInProps> = ({ transport, clockSync, accent }) => {
  const [secondsLeft, setSecondsLeft] = useState<number | null>(null);

  const playing = transport?.playing ?? false;
  const startAt = transport?.startAt ?? 0;
  useEffect(() => {
    if (!playing) {
      setSecondsLeft(null);
      return;
    }
    const tick = () => {
      const remainingMs = clockSync.serverToLocal(startAt) - performance.now();
      setSecondsLeft(remainingMs > 0 ? Math.ceil(remainingMs / 1000) : null);
      return remainingMs > 0;
    };
    if (!tick()) {
      return;
    }
    // Cleared once, whether the countdown or the effect's cleanup gets there
    // first.
    let timer = setInterval(() => {
      if (!tick()) {
        stop();
      }
    }, TICK_MS);
    const stop = () => {
      if (timer !== 0) {
        clearInterval(timer);
        timer = 0;
      }
    };
    return stop;
  }, [playing, startAt, clockSync]);

  if (secondsLeft === null) {
    return null;
  }
  return (
    <View
      isUserInteractionEnabled={false}
      layout={{
        position: 'absolute',
        top: 0,
        right: 0,
        bottom: 0,
        left: 0,
        alignItems: 'center',
        justifyContent: 'center',
      }}
      style={{ background: `${colors.background}cc` }}
    >
      <Text fontSize={120} fontWeight="bold" color={accent}>
        {String(secondsLeft)}
      </Text>
    </View>
  );
};

export default CountIn;
