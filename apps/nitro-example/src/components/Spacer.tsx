import { View } from 'nitro-ui-renderer';

interface SpacerProps {
  size: number;
}

const Vertical = ({ size }: SpacerProps) => <View layout={{ height: size }} />;
const Horizontal = ({ size }: SpacerProps) => <View layout={{ width: size }} />;

export default { Vertical, Horizontal };
