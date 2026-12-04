import type { FC } from 'react';
import { Text } from 'nitro-ui-renderer';

import { Container } from '../components';
import { colors } from '../styles';

/** Stands in for a screen that has no NitroUI version yet. */
export function notPorted(reason: string): FC {
  return function NotPorted() {
    return (
      <Container centered>
        <Text color={colors.textSecondary} fontSize={15} textAlign="center">
          {reason}
        </Text>
      </Container>
    );
  };
}
