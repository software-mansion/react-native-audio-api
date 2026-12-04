import { useEffect, useState } from 'react';
import type { ComponentProps } from 'react';
import { Text } from 'nitro-ui-renderer';

import { formatClock } from '../../../utils/formatClock';

interface CallTimerProps extends Omit<ComponentProps<typeof Text>, 'children'> {
  /** `Date.now()` when the call connected. */
  since: number;
}

/** Elapsed call time as mm:ss, ticking once a second. */
export function CallTimer({ since, ...textProps }: CallTimerProps) {
  const [now, setNow] = useState(Date.now);

  useEffect(() => {
    const timer = setInterval(() => setNow(Date.now()), 1000);
    return () => clearInterval(timer);
  }, []);

  return <Text {...textProps}>{formatClock((now - since) / 1000, true)}</Text>;
}
