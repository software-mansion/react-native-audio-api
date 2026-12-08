import { useImperativeHandle, useLayoutEffect, useRef } from 'react';
import type { Ref } from 'react';
import { Image, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { colors } from '../../styles';
import type { ProgressHandle } from './CoverBackdrop';
import type { Cover } from './tracks';

interface ArtworkStackProps {
  covers: Cover[];
  /** Index of the cover shown at first; `ref.setProgress` moves on from it. */
  initialProgress: number;
  size: number;
  ref: Ref<ProgressHandle>;
}

/** How far the upcoming cover peeks out from behind the current one. */
const peekOffset = 30;
const peekScale = 0.9;
const peekOpacity = 0.55;
const gapWhenSwipedAway = 24;
const cornerRadius = 22;

/**
 * The covers, positioned by their distance from the progress: the current one
 * centred, the next one tucked behind it to the right, and the previous one
 * slid off to the left. Swiping moves the progress, so the next cover grows out
 * of its peek while the current one slides away. The swipe itself is handled by
 * the screen, over a wider area than the artwork.
 */
function ArtworkStack({
  covers,
  initialProgress,
  size,
  ref,
}: ArtworkStackProps) {
  const coverViews = useRef<(ViewRef | null)[]>([]);
  const shownProgress = useRef(initialProgress);

  const setProgress = (progress: number) => {
    shownProgress.current = progress;
    coverViews.current.forEach((view, index) => {
      if (!view) {
        return;
      }
      const distance = index - progress;
      if (distance <= 0) {
        // The previous cover stays one slide to the left, its edge just visible.
        view.opacity = distance >= -1 ? 1 : 0;
        view.setTranslation(distance * (size + gapWhenSwipedAway), 0, 0);
        view.setScale(1, 1, 1);
        return;
      }
      // Only the next cover peeks; later ones wait, hidden, behind it.
      const peek = Math.min(distance, 1);
      const scale = 1 - (1 - peekScale) * peek;
      view.opacity = distance <= 1 ? 1 - (1 - peekOpacity) * peek : 0;
      view.setTranslation(peek * peekOffset, 0, 0);
      view.setScale(scale, scale, 1);
    });
  };

  useImperativeHandle(ref, () => ({ setProgress }));

  // Also after a resize: the slide distance follows the size.
  useLayoutEffect(() => {
    setProgress(shownProgress.current);
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [size]);

  return (
    <View layout={{ alignSelf: 'center', width: size, height: size }}>
      {/* Later covers are drawn first, so earlier ones stay on top. */}
      {covers
        .map((cover, index) => (
          <View
            key={index}
            ref={(view) => {
              coverViews.current[index] = view;
            }}
            layout={{ position: 'absolute', width: size, height: size }}
            style={{
              cornerRadius,
              background: colors.recess,
              boxShadow: [
                { offsetX: 0, offsetY: 20, blurRadius: 40, color: '#00000073' },
              ],
            }}
          >
            <Image
              image={cover}
              resizeMode="cover"
              layout={{ width: size, height: size }}
              style={{ cornerRadius }}
            />
          </View>
        ))
        .reverse()}
    </View>
  );
}

export default ArtworkStack;
