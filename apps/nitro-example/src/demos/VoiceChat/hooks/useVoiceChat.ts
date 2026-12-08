import { useCallback, useEffect, useRef, useState } from 'react';
import { useNavigation } from 'nitro-ui-navigation';
import { AudioManager } from 'nitro-audio-api';

import type { RootNavigation } from '../../../navigation/RootStack';
import { VoiceSession } from '../voiceSession';
import type { SessionStatus, TranscriptEntry } from '../voiceSession';

export function useVoiceChat() {
  const navigation = useNavigation<RootNavigation>();
  const [status, setStatus] = useState<SessionStatus>('idle');
  const [assistantSpeaking, setAssistantSpeaking] = useState(false);
  const [muted, setMuted] = useState(false);
  /** When the current call connected, for the call timer. */
  const [connectedAt, setConnectedAt] = useState<number | null>(null);
  const [detail, setDetail] = useState<string | null>(null);
  const [speaking, setSpeaking] = useState(false);
  const [entries, setEntries] = useState<TranscriptEntry[]>([]);
  const sessionRef = useRef<VoiceSession | null>(null);
  const requestingPermission = useRef(false);

  useEffect(() => {
    const session = new VoiceSession({
      onStatus: (nextStatus, nextDetail) => {
        setStatus(nextStatus);
        setDetail(nextDetail ?? null);
        setConnectedAt((current) =>
          nextStatus === 'connected' ? (current ?? Date.now()) : null
        );
      },
      onSpeechActivity: setSpeaking,
      onAssistantSpeaking: setAssistantSpeaking,
      onTranscript: (entry) => {
        setEntries((current) => {
          const index = current.findIndex((item) => item.id === entry.id);
          const next = [...current];
          if (index === -1) {
            next.push(entry);
          } else {
            next[index] = entry;
          }
          return next.sort((left, right) => left.order - right.order);
        });
      },
    });
    sessionRef.current = session;
    return () => {
      sessionRef.current = null;
      session.dispose().catch(() => undefined);
    };
  }, []);

  useEffect(
    () =>
      navigation.addListener('blur', () => {
        sessionRef.current?.disconnect().catch(() => undefined);
      }),
    [navigation]
  );

  const toggleConnection = useCallback(async () => {
    const session = sessionRef.current;
    if (!session) {
      return;
    }
    if (status === 'connected' || status === 'connecting') {
      session.disconnect().catch(() => undefined);
      return;
    }
    if (requestingPermission.current) {
      return;
    }
    requestingPermission.current = true;
    try {
      // Finish permission UI before starting a session.
      const permission = await AudioManager.checkRecordingPermissions();
      if (permission !== 'Granted') {
        await AudioManager.requestRecordingPermissions();
      }
      if (sessionRef.current !== session || !navigation.isFocused()) {
        return;
      }
    } catch {
      setStatus('error');
      setDetail('Could not request microphone permission');
      return;
    } finally {
      requestingPermission.current = false;
    }
    setEntries([]);
    setDetail(null);
    setMuted(false);
    session.setMuted(false);
    session.connect().catch(() => undefined);
  }, [navigation, status]);

  const toggleMuted = useCallback(() => {
    setMuted((current) => {
      sessionRef.current?.setMuted(!current);
      return !current;
    });
  }, []);

  return {
    status,
    detail,
    speaking,
    assistantSpeaking,
    muted,
    connectedAt,
    entries,
    toggleConnection,
    toggleMuted,
  };
}
