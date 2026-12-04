import { Text } from 'nitro-ui-renderer';

import { colors } from '../styles';
import { Pressable } from '../ui/Pressable';
import AppIcon, { type AppIconName } from './AppIcon';
import IconBadge from './IconBadge';

interface ListRowProps {
  title: string;
  icon: AppIconName;
  iconColor: string;
  onPress: () => void;
}

/** A navigation row for `ListSection`: badge, title and a trailing chevron. */
function ListRow({ title, icon, iconColor, onPress }: ListRowProps) {
  return (
    <Pressable
      onPress={onPress}
      layout={{
        minHeight: 52,
        paddingLeft: 12,
        paddingRight: 14,
        flexDirection: 'row',
        alignItems: 'center',
        gap: 12,
      }}
    >
      <IconBadge icon={icon} color={iconColor} />
      <Text
        fontSize={17}
        color={colors.textPrimary}
        numberOfLines={1}
        layout={{ flex: 1 }}
      >
        {title}
      </Text>
      <AppIcon name="chevron-right" size={18} color={colors.textMuted} />
    </Pressable>
  );
}

export default ListRow;
