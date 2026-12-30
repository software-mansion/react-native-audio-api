import { View } from 'nitro-ui-renderer';

import { Label } from './Label';
import { Fly } from './motion';

interface TitleProps {
  /** Lines of up to five letters. */
  lines: readonly string[];
  tagline: string;
}

/** A screen's huge title, whose letters drop in one by one. */
export function Title({ lines, tagline }: TitleProps) {
  return (
    <View>
      {lines.map((line, row) => (
        <View key={line} layout={{ flexDirection: 'row' }}>
          {line.split('').map((letter, column) => (
            <Fly
              key={column}
              from={{ y: -240, rotate: -50, opacity: 0 }}
              duration={0.9}
              damping={0.5}
              delay={0.07 * (row * 5 + column)}
            >
              <Label fontSize={98} lineHeight={96}>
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
        {tagline}
      </Label>
    </View>
  );
}
