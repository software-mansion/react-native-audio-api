import type { ComponentProps } from 'react';
import { View } from 'nitro-ui-renderer';

import { colors, layout as appLayout } from '../styles';

type ViewProps = ComponentProps<typeof View>;

/** A `surface` panel with the card radius, 16 padding and an 8 gap. */
function Card({ layout, style, ...props }: ViewProps) {
  return (
    <View
      layout={{
        padding: appLayout.screenPadding,
        gap: appLayout.spacing,
        ...layout,
      }}
      style={{
        background: colors.surface,
        cornerRadius: appLayout.cardRadius,
        ...style,
      }}
      {...props}
    />
  );
}

export default Card;
