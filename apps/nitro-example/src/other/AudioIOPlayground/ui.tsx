import type { PropsWithChildren } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { Button, Card, Switch } from '../../components';
import { colors, layout, typography } from '../../styles';

/**
 * Fits "Output route", the longest title, so every caption starts in one
 * column.
 */
const BUTTON_WIDTH = 120;

const fieldRow = {
  flexDirection: 'row',
  alignItems: 'center',
  gap: layout.spacing,
} as const;

export function Section({
  title,
  children,
}: PropsWithChildren<{ title: string }>) {
  return (
    <Card>
      <Text {...typography.sectionTitle}>{title}</Text>
      {children}
    </Card>
  );
}

function FieldLabel({ text }: { text: string }) {
  return (
    <Text color={colors.textSecondary} fontSize={14} layout={{ width: 80 }}>
      {text}
    </Text>
  );
}

export function Field({
  label,
  children,
}: PropsWithChildren<{ label: string }>) {
  return (
    <View layout={fieldRow}>
      <FieldLabel text={label} />
      <View layout={{ flex: 1 }}>{children}</View>
    </View>
  );
}

/** The library call behind the control above it or beside it. */
export function Call({ text }: { text: string }) {
  return (
    <Text color={colors.textMuted} fontSize={11}>
      {text}
    </Text>
  );
}

interface CallButtonProps {
  title: string;
  call: string;
  onPress: () => void;
  disabled?: boolean;
}

/** One action per row, so a button never moves when a caption wraps. */
export function CallButton({
  title,
  call,
  onPress,
  disabled,
}: CallButtonProps) {
  return (
    <View layout={fieldRow}>
      <Button
        title={title}
        onPress={onPress}
        disabled={disabled}
        minWidth={BUTTON_WIDTH}
      />
      <View layout={{ flex: 1 }}>
        <Call text={call} />
      </View>
    </View>
  );
}

export function StatusText({ text }: { text: string }) {
  return (
    <Text color={colors.yellow} fontSize={14}>
      {text}
    </Text>
  );
}

interface LabeledSwitchProps {
  label: string;
  value: boolean;
  onValueChange: (value: boolean) => void;
}

export function LabeledSwitch({
  label,
  value,
  onValueChange,
}: LabeledSwitchProps) {
  return (
    <View layout={fieldRow}>
      <FieldLabel text={label} />
      <Switch value={value} onValueChange={onValueChange} />
    </View>
  );
}
