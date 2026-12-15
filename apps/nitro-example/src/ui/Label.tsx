import type { ComponentProps } from 'react';
import { Text } from 'nitro-ui-renderer';

/** The app's text: white and heavy unless told otherwise. */
export function Label(props: ComponentProps<typeof Text>) {
  return (
    <Text color="#ffffff" fontWeight="bold" iosRenderer="label" {...props} />
  );
}
