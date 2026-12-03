import { useEffect, useState } from 'react';
import { useRootContext } from 'nitro-ui-renderer';

/** The screen's size, kept current: NitroUI has no `useWindowDimensions`. */
export function useWindowSize() {
  const controller = useRootContext();
  const [size, setSize] = useState(() => {
    const { width, height } = controller.view.getFrame();
    return { width, height };
  });

  useEffect(() => {
    const subscription = controller.addOnSizeChangedListener(setSize);
    return () => subscription.remove();
  }, [controller]);

  return size;
}
