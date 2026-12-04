import { Text } from 'nitro-ui-renderer';

import { Spacer } from '../components';
import { colors } from '../styles';

export interface UnsupportedNoticeProps {
  title: string;
  message: string;
}

function UnsupportedNotice({ title, message }: UnsupportedNoticeProps) {
  return (
    <>
      <Text color={colors.textPrimary} fontSize={24} fontWeight="bold">
        {title}
      </Text>
      <Spacer.Vertical size={12} />
      <Text
        color={colors.textSecondary}
        fontSize={14}
        lineHeight={16}
        textAlign="center"
        layout={{ maxWidth: 280 }}
      >
        {message}
      </Text>
    </>
  );
}

export default UnsupportedNotice;
