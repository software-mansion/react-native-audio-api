import { useLayoutEffect, useRef } from 'react';
import type { ComponentProps } from 'react';
import { Image, useSafeAreaInsets, View } from 'nitro-ui-renderer';

import bell from './icons/bell.svg';
import piano from './icons/piano.svg';
import snowflake from './icons/snowflake.svg';
import { colors } from './ui/colors';
import { useTap } from './ui/gestures';
import { Label } from './ui/Label';
import { fly } from './ui/motion';
import type { ViewHandle } from './ui/motion';
import { useWindowSize } from './ui/useWindowSize';

const badgeSize = 48;

interface CardProps {
  icon: ComponentProps<typeof Image>['image'];
  color: string;
  title: string;
  subtitle: string;
  onPick: () => void;
}

function DemoCard({ icon, color, title, subtitle, onPick }: CardProps) {
  const gestures = useTap(onPick);
  return (
    <View
      gestureRecognizers={gestures}
      layout={{
        flexDirection: 'row',
        alignItems: 'center',
        padding: 16,
        gap: 14,
      }}
      style={{ background: colors.surface, cornerRadius: 22 }}
    >
      <View
        layout={{
          width: badgeSize,
          height: badgeSize,
          alignItems: 'center',
          justifyContent: 'center',
        }}
        style={{ background: color, cornerRadius: badgeSize * 0.27 }}
      >
        <Image image={icon} layout={{ width: 28, height: 28 }} />
      </View>
      <View layout={{ flex: 1, gap: 3 }}>
        <Label fontSize={20} color={colors.textPrimary}>
          {title}
        </Label>
        <Label fontSize={15} fontWeight="regular" color={colors.textSecondary}>
          {subtitle}
        </Label>
      </View>
    </View>
  );
}

/**
 * The plain background. It fades, because the picture of the screen that opens
 * or closes is behind it, and it is wider than the screen, which moves aside
 * less than the other one.
 */
function Cover({ isShown }: { isShown: boolean }) {
  const { width, height } = useWindowSize();
  const view = useRef<ViewHandle>(null);
  const wasShown = useRef(isShown);
  useLayoutEffect(() => {
    if (wasShown.current === isShown) return;
    wasShown.current = isShown;
    const [from, to] = isShown ? [0, 1] : [1, 0];
    fly(view.current, { opacity: from }, { opacity: to }, { duration: 0.35 });
  }, [isShown]);
  return (
    <View
      ref={view}
      isUserInteractionEnabled={false}
      layout={{
        position: 'absolute',
        left: -width,
        top: 0,
        width: width * 3,
        height,
      }}
      style={{ background: colors.background }}
    />
  );
}

interface HomeProps {
  /** Whether the screen in front has a picture behind it. */
  isLeaving: boolean;
  onOpenElise: () => void;
  /** Null where the globe can't be drawn. */
  onOpenGlobe: (() => void) | null;
  onOpenStress: () => void;
}

export default function Home({
  isLeaving,
  onOpenElise,
  onOpenGlobe,
  onOpenStress,
}: HomeProps) {
  const insets = useSafeAreaInsets();
  return (
    <View layout={{ flex: 1 }}>
      <Cover isShown={!isLeaving} />
      <View
        layout={{
          flex: 1,
          paddingHorizontal: 16,
          paddingTop: insets.top + 48,
          paddingBottom: insets.bottom + 24,
        }}
      >
        <Label
          fontSize={34}
          color={colors.textPrimary}
          layout={{ marginHorizontal: 4 }}
        >
          Nitro Audio
        </Label>
        <Label
          fontSize={15}
          fontWeight="regular"
          color={colors.textMuted}
          layout={{ marginTop: 4, marginBottom: 24, marginHorizontal: 4 }}
        >
          Demos of nitro-audio-api
        </Label>
        <View layout={{ gap: 12 }}>
          <DemoCard
            icon={piano}
            color={colors.purple}
            title="Nitro Elise"
            subtitle="A rhythm game"
            onPick={onOpenElise}
          />
          {onOpenGlobe && (
            <DemoCard
              icon={snowflake}
              color={colors.blue}
              title="Snow Globe"
              subtitle="A music box you shake"
              onPick={onOpenGlobe}
            />
          )}
          <DemoCard
            icon={bell}
            color={colors.yellow}
            title="Bell Storm"
            subtitle="Up to 2000 sounds at once"
            onPick={onOpenStress}
          />
        </View>
      </View>
    </View>
  );
}
