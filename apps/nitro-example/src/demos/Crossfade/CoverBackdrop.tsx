import { useImperativeHandle, useLayoutEffect, useRef } from 'react';
import type { Ref } from 'react';
import { Image, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import type { Cover } from './tracks';

/** A view that follows a fractional track index set from a frame loop. */
export interface ProgressHandle {
  setProgress: (progress: number) => void;
}

interface CoverBackdropProps {
  covers: Cover[];
  /** Index of the cover shown at first; `ref.setProgress` moves on from it. */
  initialProgress: number;
  ref: Ref<ProgressHandle>;
}

/**
 * NitroUI has no image blur, so the cover is magnified until only its colours
 * are left to read, and dimmed more than the blurred one was.
 */
const magnification = 4;

const fill = {
  position: 'absolute',
  left: 0,
  top: 0,
  right: 0,
  bottom: 0,
} as const;

/**
 * The current cover, magnified and dimmed, filling the screen behind the
 * player. It blends to the next cover along with the audio crossfade.
 *
 * Layers are stacked in index order: the one at `floor(progress)` is opaque and
 * the next one fades in over it; the rest are hidden.
 */
function CoverBackdrop({ covers, initialProgress, ref }: CoverBackdropProps) {
  const layers = useRef<(ViewRef | null)[]>([]);

  const setProgress = (progress: number) => {
    const base = Math.floor(progress);
    layers.current.forEach((layer, index) => {
      if (!layer) {
        return;
      }
      if (index === base) {
        layer.opacity = 1;
      } else {
        layer.opacity = index === base + 1 ? progress - base : 0;
      }
    });
  };

  useImperativeHandle(ref, () => ({ setProgress }));

  useLayoutEffect(() => {
    setProgress(initialProgress);
    // Only the first placement; the owner moves it from then on.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  return (
    <View
      isUserInteractionEnabled={false}
      layout={{ ...fill, overflow: 'hidden' }}
    >
      {covers.map((cover, index) => (
        <View
          key={index}
          ref={(view) => {
            layers.current[index] = view;
          }}
          layout={fill}
        >
          <Image
            image={cover}
            resizeMode="cover"
            layout={fill}
            style={{ scale: magnification }}
          />
        </View>
      ))}
      <View
        layout={fill}
        style={{
          background: {
            type: 'linear-gradient',
            colors: [
              'rgba(20, 18, 40, 0.6)',
              'rgba(20, 18, 40, 0.85)',
              'rgba(20, 18, 40, 0.95)',
            ],
            locations: [0, 0.6, 1],
            start: { x: 0.5, y: 0 },
            end: { x: 0.5, y: 1 },
          },
        }}
      />
    </View>
  );
}

export default CoverBackdrop;
