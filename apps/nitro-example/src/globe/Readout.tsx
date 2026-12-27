import { useEffect, useState } from 'react';

import { Label } from '../ui/Label';
import { globe } from './renderer';

const refreshMs = 250;

/** What it takes to run the globe, live. */
export function Readout({ countVoices }: { countVoices: () => number }) {
  const [text, setText] = useState(' ');
  useEffect(() => {
    const refresh = () => {
      const voices = countVoices();
      const frames = globe?.framesPerSecond() ?? 0;
      setText(`${voices} voices · 0 audio files · ${frames} GPU fps`);
    };
    refresh();
    const timer = setInterval(refresh, refreshMs);
    return () => clearInterval(timer);
  }, [countVoices]);

  return (
    <Label fontSize={13} fontWeight="semibold">
      {text}
    </Label>
  );
}
