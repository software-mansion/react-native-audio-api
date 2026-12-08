import { Text } from 'nitro-ui-renderer';

import { Card } from '../components';
import { typography } from '../styles';

function EmptyState({ message }: { message: string }) {
  return (
    <Card>
      <Text {...typography.hint}>{message}</Text>
    </Card>
  );
}

export default EmptyState;
