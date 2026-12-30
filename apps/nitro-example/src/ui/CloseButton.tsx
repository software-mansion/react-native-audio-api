import { useSafeAreaInsets, View } from 'nitro-ui-renderer';

import { useTap } from './gestures';
import { Label } from './Label';

/** Leaves the screen, from its top left corner. */
export function CloseButton({ onPress }: { onPress: () => void }) {
  const insets = useSafeAreaInsets();
  const gestures = useTap(onPress);
  return (
    <View
      gestureRecognizers={gestures}
      layout={{ position: 'absolute', left: 8, top: insets.top, padding: 12 }}
    >
      <Label fontSize={20} color="rgba(255,255,255,0.5)">
        ✕
      </Label>
    </View>
  );
}
