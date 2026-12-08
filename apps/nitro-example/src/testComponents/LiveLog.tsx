import { Text } from 'nitro-ui-renderer';

import { Card } from '../components';
import { colors } from '../styles';
import EmptyState from './EmptyState';
import SectionTitle from './SectionTitle';

export interface LiveLogProps {
  entries: string[];
  emptyMessage: string;
}

function LiveLog({ entries, emptyMessage }: LiveLogProps) {
  return (
    <>
      <SectionTitle title="Live Log" />
      {entries.length === 0 ? (
        <EmptyState message={emptyMessage} />
      ) : (
        <Card>
          {entries.map((entry, index) => (
            <Text
              key={index}
              color={colors.textSecondary}
              fontSize={12}
              lineHeight={18}
            >
              {entry}
            </Text>
          ))}
        </Card>
      )}
    </>
  );
}

export default LiveLog;
