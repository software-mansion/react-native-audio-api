import { useSafeAreaInsets, View } from 'nitro-ui-renderer';

import { Card } from './ui/Card';
import { Title } from './ui/Title';

interface HomeProps {
  onOpenElise: () => void;
  /** Null where the globe can't be drawn. */
  onOpenGlobe: (() => void) | null;
}

export default function Home({ onOpenElise, onOpenGlobe }: HomeProps) {
  const insets = useSafeAreaInsets();
  return (
    <View
      layout={{
        flex: 1,
        justifyContent: 'space-between',
        paddingHorizontal: 22,
        paddingTop: insets.top + 52,
        paddingBottom: insets.bottom + 32,
      }}
    >
      <Title
        lines={['NITRO', 'AUDIO']}
        tagline="No audio files. Every sound is synthesized."
      />
      <View layout={{ gap: 20 }}>
        <Card
          isLarge
          title="Nitro Elise"
          subtitle="Beethoven, but you are the drop"
          colors={['#ff4fd8', '#a56bff', '#5b8cff']}
          onPick={onOpenElise}
        />
        {onOpenGlobe && (
          <Card
            isLarge
            title="Snow Globe"
            subtitle="A music box you shake"
            colors={['#1f5fae', '#9fd8ff', '#c2384a']}
            onPick={onOpenGlobe}
          />
        )}
      </View>
    </View>
  );
}
