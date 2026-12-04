import React, { PropsWithChildren } from 'react';
import { StyleSheet, Text, View } from 'react-native';

import { colors } from '../styles';

type LabeledRowProps = PropsWithChildren<{ label: string }>;

/** A label and the control it names (usually a `Select`), side by side. */
const LabeledRow: React.FC<LabeledRowProps> = ({ label, children }) => (
  <View style={styles.row}>
    <Text style={styles.label}>{label}</Text>
    <View style={styles.control}>{children}</View>
  </View>
);

export default LabeledRow;

const labelWidth = 120;

const styles = StyleSheet.create({
  row: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: 12,
  },
  label: {
    minWidth: labelWidth,
    fontSize: 16,
    color: colors.textPrimary,
  },
  control: {
    flex: 1,
  },
});
