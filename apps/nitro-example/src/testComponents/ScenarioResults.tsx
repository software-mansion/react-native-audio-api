import { Text, View } from 'nitro-ui-renderer';

import { Card } from '../components';
import { colors, typography } from '../styles';
import EmptyState from './EmptyState';
import SectionTitle from './SectionTitle';
import StatusPill from './StatusPill';
import StepRow from './StepRow';
import type { ScenarioItem } from './types';

export interface ScenarioResultsProps {
  scenarios: ScenarioItem[];
  emptyMessage: string;
  title?: string;
}

function ScenarioResults({
  scenarios,
  emptyMessage,
  title = 'Scenario Results',
}: ScenarioResultsProps) {
  return (
    <>
      <SectionTitle title={title} />
      {scenarios.length === 0 ? (
        <EmptyState message={emptyMessage} />
      ) : (
        scenarios.map((scenario) => (
          <Card key={scenario.id}>
            <View
              layout={{ alignItems: 'center', flexDirection: 'row', gap: 12 }}
            >
              <Text
                color={colors.textPrimary}
                fontSize={16}
                fontWeight="bold"
                layout={{ flex: 1 }}
              >
                {scenario.title}
              </Text>
              <StatusPill status={scenario.status} />
            </View>
            <Text {...typography.hint}>{scenario.durationLabel}</Text>
            {scenario.steps.map((step) => (
              <StepRow key={step.id} step={step} />
            ))}
          </Card>
        ))
      )}
    </>
  );
}

export default ScenarioResults;
