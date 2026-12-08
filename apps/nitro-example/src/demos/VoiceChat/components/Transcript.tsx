import { Text, View } from 'nitro-ui-renderer';

import { colors } from '../../../styles';
import type { TranscriptEntry } from '../voiceSession';

interface TranscriptProps {
  entries: TranscriptEntry[];
  /** Highlights the last assistant line while its audio plays. */
  assistantSpeaking: boolean;
  /** Shown before the first turn. */
  placeholder: string;
}

const fadeHeight = 48;

/**
 * The conversation so far, newest at the bottom: your turns as tinted bubbles
 * on the right, the assistant's as plain text. Older lines fade out under the
 * top edge.
 *
 * A NitroUI scroll view cannot be scrolled from code, so the lines sit in a
 * clipped view that keeps the newest ones in sight: older lines leave through
 * the top and cannot be scrolled back.
 */
export function Transcript({
  entries,
  assistantSpeaking,
  placeholder,
}: TranscriptProps) {
  const lastAssistantId = [...entries]
    .reverse()
    .find((entry) => entry.role === 'assistant')?.id;

  return (
    <View
      layout={{
        flex: 1,
        // Keeps older lines from showing under the transparent header.
        overflow: 'hidden',
      }}
    >
      <View
        layout={{
          flex: 1,
          justifyContent: 'flex-end',
          gap: 10,
          paddingBottom: 8,
        }}
      >
        {entries.length === 0 ? (
          <Text
            fontSize={15}
            lineHeight={21}
            color={colors.textMuted}
            textAlign="center"
            layout={{ alignSelf: 'center', maxWidth: 300 }}
          >
            {placeholder}
          </Text>
        ) : (
          entries.map((entry) =>
            entry.role === 'user' ? (
              <View
                key={entry.id}
                layout={{
                  flexShrink: 0,
                  alignSelf: 'flex-end',
                  maxWidth: '80%',
                  paddingHorizontal: 13,
                  paddingVertical: 9,
                }}
                style={{
                  cornerRadius: 18,
                  // The blue hue at 22% over the surface colour.
                  background: '#254e6e',
                }}
              >
                <Text
                  fontSize={15.5}
                  lineHeight={21}
                  color={colors.textPrimary}
                >
                  {entry.text}
                </Text>
              </View>
            ) : (
              <Text
                key={entry.id}
                fontSize={15.5}
                lineHeight={22}
                color={
                  assistantSpeaking && entry.id === lastAssistantId
                    ? colors.textPrimary
                    : colors.textSecondary
                }
                layout={{ flexShrink: 0, paddingHorizontal: 6 }}
              >
                {entry.interrupted ? `${entry.text} · interrupted` : entry.text}
              </Text>
            )
          )
        )}
      </View>
      <View
        isUserInteractionEnabled={false}
        layout={{
          position: 'absolute',
          top: 0,
          left: 0,
          right: 0,
          height: fadeHeight,
        }}
        style={{
          background: {
            type: 'linear-gradient',
            colors: [colors.background, 'rgba(35, 39, 54, 0)'],
          },
        }}
      />
    </View>
  );
}
