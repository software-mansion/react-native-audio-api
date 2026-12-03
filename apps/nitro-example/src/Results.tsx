import { View } from 'nitro-ui-renderer';

import type { Match } from './game/Match';
import type { Song } from './game/songs';
import { useTap } from './ui/gestures';
import { Label } from './ui/Label';
import { Fly } from './ui/motion';

const ranks = [
  [0.95, 'S'],
  [0.85, 'A'],
  [0.7, 'B'],
  [0, 'C'],
] as const;

function Choice({ title, onPick }: { title: string; onPick: () => void }) {
  const gestures = useTap(onPick);
  return (
    <View
      gestureRecognizers={gestures}
      layout={{ paddingHorizontal: 26, paddingVertical: 15, borderWidth: 2 }}
      style={{
        background: 'rgba(255,255,255,0.16)',
        borderColor: 'rgba(255,255,255,0.7)',
        cornerRadius: 26,
      }}
    >
      <Label fontSize={17}>{title}</Label>
    </View>
  );
}

interface ResultsProps {
  song: Song;
  match: Match;
  onReplay: () => void;
  onMenu: () => void;
}

export default function Results({
  song,
  match,
  onReplay,
  onMenu,
}: ResultsProps) {
  const rank =
    ranks.find(([accuracy]) => match.accuracy >= accuracy)?.[1] ?? 'C';
  const lines = [
    `${match.score} points`,
    `${Math.round(match.accuracy * 100)}% accuracy`,
    `${match.longestCombo} longest combo`,
  ];
  return (
    <View
      layout={{
        flex: 1,
        alignItems: 'center',
        justifyContent: 'center',
        gap: 12,
      }}
    >
      <Label
        fontSize={18}
        color="rgba(255,255,255,0.8)"
      >{`${song.title} · ${song.remix}`}</Label>
      <Fly
        from={{ scale: 5, opacity: 0, rotate: 40 }}
        duration={0.7}
        damping={0.5}
      >
        <Label fontSize={210} lineHeight={220}>
          {rank}
        </Label>
      </Fly>
      {lines.map((line, index) => (
        <Fly
          key={line}
          from={{ x: -200, opacity: 0 }}
          duration={0.6}
          damping={0.7}
          delay={0.35 + index * 0.12}
        >
          <Label fontSize={22}>{line}</Label>
        </Fly>
      ))}
      <View layout={{ flexDirection: 'row', gap: 14, marginTop: 36 }}>
        <Choice title="Again" onPick={onReplay} />
        <Choice title="Songs" onPick={onMenu} />
      </View>
    </View>
  );
}
