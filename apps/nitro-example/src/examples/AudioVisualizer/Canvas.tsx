import {
  useContext,
  createContext,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import type { FC, PropsWithChildren } from 'react';
import { View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { useLatest } from '../../ui/gestures';
import { useWindowSize } from '../../ui/useWindowSize';

interface Size {
  width: number;
  height: number;
}

type Painter = () => void;

interface CanvasContext {
  ready: boolean;
  size: Size;
  painters: Set<Painter>;
}

const CanvasContext = createContext<CanvasContext>({
  ready: false,
  size: { width: 0, height: 0 },
  painters: new Set(),
});

type CanvasProps = PropsWithChildren<{
  /** Runs the charts' painters once per display frame. */
  isAnimating: boolean;
}>;

/**
 * The largest square that fits the space it is given. Its children are views
 * positioned inside the square; they redraw through `usePainter`.
 */
const Canvas: FC<CanvasProps> = ({ isAnimating, children }) => {
  const wrapper = useRef<ViewRef>(null);
  const [side, setSide] = useState(0);
  const [painters] = useState(() => new Set<Painter>());
  // A resize lays the wrapper out again without a commit of its own.
  useWindowSize();

  const context = useMemo(
    () => ({ ready: side > 0, size: { width: side, height: side }, painters }),
    [side, painters]
  );

  // NitroUI reports no layout events: the wrapper is measured after each
  // commit, once the platform has laid it out.
  useLayoutEffect(() => {
    const frame = requestAnimationFrame(() => {
      const { width, height } = wrapper.current?.getFrame() ?? {
        width: 0,
        height: 0,
      };
      setSide(Math.max(0, Math.min(width, height)));
    });
    return () => cancelAnimationFrame(frame);
  });

  useEffect(() => {
    if (!isAnimating) {
      return;
    }

    let frame = requestAnimationFrame(function paintFrame() {
      painters.forEach((paint) => paint());
      frame = requestAnimationFrame(paintFrame);
    });

    return () => cancelAnimationFrame(frame);
  }, [isAnimating, painters]);

  return (
    <View
      ref={wrapper}
      layout={{
        flex: 1,
        width: '100%',
        alignSelf: 'stretch',
        justifyContent: 'center',
        alignItems: 'center',
      }}
    >
      {context.ready ? (
        <View layout={{ width: side, height: side }}>
          <CanvasContext.Provider value={context}>
            {children}
          </CanvasContext.Provider>
        </View>
      ) : null}
    </View>
  );
};

export function useCanvas() {
  const canvasContext = useContext(CanvasContext);

  if (!canvasContext.ready) {
    throw new Error('Canvas is not ready');
  }

  return canvasContext;
}

/**
 * Registers the latest `paint` to run on every animated frame, and runs it once
 * whenever `layoutKey` changes so the views match their new geometry.
 */
export function usePainter(paint: Painter, layoutKey: unknown) {
  const { painters } = useCanvas();
  const latest = useLatest(paint);

  useEffect(() => {
    const painter = () => latest.current();
    painters.add(painter);
    return () => {
      painters.delete(painter);
    };
  }, [painters, latest]);

  useLayoutEffect(() => {
    latest.current();
  }, [latest, layoutKey]);
}

export default Canvas;
