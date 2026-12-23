import { useLayoutEffect, useRef } from 'react';
import type { ComponentProps, PropsWithChildren, Ref } from 'react';
import { AnimationCurve, View } from 'nitro-ui-renderer';

type ViewProps = ComponentProps<typeof View>;
export type ViewHandle = ViewProps['ref'] extends Ref<infer Handle> | undefined
  ? Handle
  : never;

/** Offsets in points, rotation in degrees. Left-out values stay at rest. */
export interface Pose {
  x?: number;
  y?: number;
  scale?: number;
  rotate?: number;
  opacity?: number;
}

export interface Timing {
  /** Seconds. */
  duration: number;
  delay?: number;
  curve?: AnimationCurve;
  /**
   * Springs instead of following `curve`: the damping ratio, 1 for no
   * overshoot.
   */
  damping?: number;
}

function applyPose(
  view: ViewHandle,
  { x = 0, y = 0, scale = 1, rotate = 0, opacity = 1 }: Pose
) {
  view.setTranslation(x, y, 0);
  view.setScale(scale, scale, 1);
  view.setRotation(rotate);
  view.opacity = opacity;
}

/**
 * Moves a view between two poses. The platform animates it, so a busy JS thread
 * can't stall it. Returns the running animation.
 */
export function fly(
  view: ViewHandle | null,
  from: Pose,
  to: Pose,
  timing: Timing
) {
  if (!view) return null;
  const { duration, delay, curve = AnimationCurve.EaseOut, damping } = timing;
  applyPose(view, from);
  const settle = () => applyPose(view, to);
  const animator =
    damping === undefined
      ? view.animate(duration, curve, settle)
      : view.animateSpring(duration, damping, settle);
  animator.startAnimation(delay);
  return animator;
}

type FlyProps = PropsWithChildren<
  Pick<ViewProps, 'layout' | 'style'> & Timing & { from: Pose; to?: Pose }
>;

/** A view that plays one animation when it appears. It never intercepts touches. */
export function Fly({
  from,
  to = {},
  layout,
  style,
  children,
  ...timing
}: FlyProps) {
  const ref = useRef<ViewHandle>(null);
  useLayoutEffect(() => {
    fly(ref.current, from, to, timing);
    // Plays once: a re-render must not restart it.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);
  return (
    <View
      ref={ref}
      layout={layout}
      style={style}
      isUserInteractionEnabled={false}
    >
      {children}
    </View>
  );
}
