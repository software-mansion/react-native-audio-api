import type { PropsWithChildren } from 'react';
import { ScrollView, ScrollViewContent, Text, View } from 'nitro-ui-renderer';

import { Button, Card, Container } from '../components';
import { colors, typography } from '../styles';
import type { ControlAction, SummaryItem } from './types';

interface TestLayoutProps {
  /** What the screen checks; the native header already shows its name. */
  description: string;
  actions: ControlAction[];
  summary?: SummaryItem[];
  currentStep?: string;
}

const row = { flexDirection: 'row', gap: 8 } as const;

/**
 * Test screen frame: description, summary badges, current step and controls
 * stay pinned while the results (children) scroll beneath them.
 */
function TestLayout({
  description,
  actions,
  summary,
  currentStep,
  children,
}: PropsWithChildren<TestLayoutProps>) {
  return (
    <Container layout={{ gap: 12 }}>
      <Text {...typography.hint}>{description}</Text>
      {summary ? (
        <View layout={row}>
          {summary.map((item) => (
            <Card
              key={item.label}
              layout={{ flex: 1, gap: 2, padding: 12 }}
              style={{ cornerRadius: 16 }}
            >
              <Text {...typography.caption}>{item.label.toUpperCase()}</Text>
              <Text color={colors.textPrimary} fontSize={15} fontWeight="bold">
                {item.value}
              </Text>
            </Card>
          ))}
        </View>
      ) : null}
      {currentStep ? (
        <Card>
          <Text {...typography.caption}>CURRENT STEP</Text>
          <Text color={colors.textPrimary} fontSize={14} lineHeight={20}>
            {currentStep}
          </Text>
        </Card>
      ) : null}
      <View layout={row}>
        {actions.map((action) => (
          <Button
            key={action.title}
            title={action.title}
            onPress={action.onPress}
            disabled={action.disabled}
            minWidth={action.minWidth}
          />
        ))}
      </View>
      <ScrollView contentInsetAdjustmentBehavior="never">
        <ScrollViewContent layout={{ gap: 12, paddingBottom: 32 }}>
          {children}
        </ScrollViewContent>
      </ScrollView>
    </Container>
  );
}

export default TestLayout;
