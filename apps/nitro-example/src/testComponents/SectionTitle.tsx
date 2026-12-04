import { Text } from 'nitro-ui-renderer';

import { typography } from '../styles';

function SectionTitle({ title }: { title: string }) {
  return <Text {...typography.sectionTitle}>{title}</Text>;
}

export default SectionTitle;
