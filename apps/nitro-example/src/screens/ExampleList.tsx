import { useNavigation } from 'nitro-ui-navigation';

import { ListRow, ListSection } from '../components';
import type { Example } from '../examples';
import type { RootNavigation } from '../navigation/RootStack';
import TabScreen from './TabScreen';

export interface ExampleListSection {
  key: string;
  title?: string;
  color: string;
  examples: Example[];
}

interface ExampleListProps {
  title: string;
  sections: ExampleListSection[];
}

function ExampleList({ title, sections }: ExampleListProps) {
  const navigation = useNavigation<RootNavigation>();

  return (
    <TabScreen title={title}>
      {sections.map((section) => (
        <ListSection key={section.key} title={section.title}>
          {section.examples.map((example) => (
            <ListRow
              key={example.key}
              title={example.title}
              icon={example.icon}
              iconColor={section.color}
              onPress={() => navigation.navigate(example.key)}
            />
          ))}
        </ListSection>
      ))}
    </TabScreen>
  );
}

export default ExampleList;
