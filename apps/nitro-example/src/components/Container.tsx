import type { ComponentProps, PropsWithChildren } from 'react';
import { useSafeAreaInsets, View } from 'nitro-ui-renderer';

import { colors, layout } from '../styles';

type ContainerProps = PropsWithChildren<{
  /** Merged over the container's own layout. */
  layout?: ComponentProps<typeof View>['layout'];
  centered?: boolean;
  disablePadding?: boolean;
}>;

const contentGapBelowHeader = 8;

/**
 * Screen root for stack screens: content starts below the native header and
 * stays clear of the home indicator.
 */
function Container({
  children,
  layout: layoutOverrides,
  centered,
  disablePadding,
}: ContainerProps) {
  const insets = useSafeAreaInsets();

  return (
    <View
      layout={{
        flex: 1,
        paddingTop: insets.top + contentGapBelowHeader,
        paddingBottom: insets.bottom,
        paddingLeft: insets.left + (disablePadding ? 0 : layout.screenPadding),
        paddingRight:
          insets.right + (disablePadding ? 0 : layout.screenPadding),
        ...(centered && { alignItems: 'center', justifyContent: 'center' }),
        ...layoutOverrides,
      }}
      style={{ background: colors.background }}
    >
      {children}
    </View>
  );
}

export default Container;
