import { useCallback, useSyncExternalStore } from 'react';
import { useRootContext } from 'nitro-ui-renderer';

/** The screen's size, kept current: NitroUI has no `useWindowDimensions`. */
export function useWindowSize() {
  const controller = useRootContext();
  const subscribe = useCallback(
    (onChange: () => void) => {
      const subscription = controller.addOnSizeChangedListener(onChange);
      return () => subscription.remove();
    },
    [controller]
  );
  const width = useSyncExternalStore(
    subscribe,
    () => controller.view.getFrame().width
  );
  const height = useSyncExternalStore(
    subscribe,
    () => controller.view.getFrame().height
  );
  return { width, height };
}
