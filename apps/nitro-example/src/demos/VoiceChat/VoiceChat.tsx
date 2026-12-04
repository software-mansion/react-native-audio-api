import type { FC } from 'react';
import { Text, View } from 'nitro-ui-renderer';

import { Container } from '../../components';
import { colors } from '../../styles';
import { useWindowSize } from '../../ui/useWindowSize';
import { CallControls } from './components/CallControls';
import { CallTimer } from './components/CallTimer';
import { Transcript } from './components/Transcript';
import { useVoiceChat } from './hooks/useVoiceChat';
import type { OrbState } from './orb/orbPalettes';
import VoiceOrb from './orb/VoiceOrb';
import type { SessionStatus } from './voiceSession';

const ORB_SHARE_OF_WIDTH = 0.58;
const MAX_ORB_SIZE = 240;

const IDLE_PLACEHOLDER =
  'Talk naturally. The assistant can respond while you speak, and your voice interrupts unfinished replies.';
const IN_CALL_PLACEHOLDER = 'The assistant is listening. Say hello to start.';

function orbState(
  status: SessionStatus,
  assistantSpeaking: boolean,
  muted: boolean
): OrbState {
  switch (status) {
    case 'connected':
      if (assistantSpeaking) {
        return 'speaking';
      }
      return muted ? 'paused' : 'listening';
    case 'error':
      return 'error';
    default:
      return 'idle';
  }
}

function statusWord(
  status: SessionStatus,
  assistantSpeaking: boolean,
  muted: boolean
): string | null {
  switch (status) {
    case 'connecting':
      return 'Connecting';
    case 'connected':
      if (assistantSpeaking) {
        return 'Speaking';
      }
      return muted ? 'Muted' : 'Listening';
    case 'error':
      return 'Couldn’t connect';
    default:
      return null;
  }
}

const VoiceChat: FC = () => {
  const { width } = useWindowSize();
  const orbSize = Math.min(
    MAX_ORB_SIZE,
    Math.round(width * ORB_SHARE_OF_WIDTH)
  );
  const {
    status,
    detail,
    speaking,
    assistantSpeaking,
    muted,
    connectedAt,
    entries,
    toggleConnection,
    toggleMuted,
  } = useVoiceChat();

  const inCall = status === 'connecting' || status === 'connected';
  const word = statusWord(status, assistantSpeaking, muted);
  const orb = orbState(status, assistantSpeaking, muted);

  return (
    <Container>
      <View layout={{ flex: 1, gap: 20, paddingBottom: 16 }}>
        <Transcript
          entries={entries}
          assistantSpeaking={assistantSpeaking}
          placeholder={inCall ? IN_CALL_PLACEHOLDER : IDLE_PLACEHOLDER}
        />

        <View layout={{ alignItems: 'center', gap: 14 }}>
          <VoiceOrb
            state={orb}
            hearing={orb === 'listening' && speaking}
            size={orbSize}
            onPress={toggleConnection}
          />
          <View layout={{ minHeight: 46, alignItems: 'center', gap: 2 }}>
            {word && (
              <Text
                fontSize={18}
                fontWeight="semibold"
                color={status === 'error' ? colors.danger : colors.textPrimary}
              >
                {word}
              </Text>
            )}
            {status === 'connected' && connectedAt !== null ? (
              <CallTimer
                since={connectedAt}
                fontSize={13}
                color={colors.textMuted}
              />
            ) : detail ? (
              <Text
                fontSize={13}
                lineHeight={18}
                color={colors.textMuted}
                textAlign="center"
                numberOfLines={3}
                layout={{ maxWidth: 300 }}
              >
                {detail}
              </Text>
            ) : null}
          </View>
        </View>

        <CallControls
          inCall={inCall}
          muted={muted}
          onStart={toggleConnection}
          onEnd={toggleConnection}
          onToggleMuted={toggleMuted}
        />
      </View>
    </Container>
  );
};

export default VoiceChat;
