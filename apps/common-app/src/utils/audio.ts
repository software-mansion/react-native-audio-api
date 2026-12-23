import { useEffect, useState } from 'react';
import {
  AudioBuffer,
  AudioContext,
  AudioManager,
  BaseAudioContext,
} from 'react-native-audio-api';

type AudioContextOptions = ConstructorParameters<typeof AudioContext>[0];
type DecodableSource = Parameters<BaseAudioContext['decodeAudioData']>[0];

/** A context owned by one screen: created on first render, closed on unmount. */
export function useAudioContext(options?: AudioContextOptions): AudioContext {
  const [context] = useState(() => new AudioContext(options));

  useEffect(
    () => () => {
      // Fast Refresh runs this cleanup again for a context it already closed.
      context.close().catch(() => {});
    },
    [context]
  );

  return context;
}

/**
 * Decodes `source` (a URL, a bundled `require`, or bytes) into `context`. Null
 * until it is ready; a decode that finishes after unmount is dropped.
 */
export function useDecodedAudio(
  context: BaseAudioContext,
  source: DecodableSource
): AudioBuffer | null {
  // Tagged with what it was decoded from, so a new source reads null at once.
  const [decoded, setDecoded] = useState<{
    context: BaseAudioContext;
    source: DecodableSource;
    buffer: AudioBuffer;
  } | null>(null);

  useEffect(() => {
    let isCancelled = false;

    context
      .decodeAudioData(source)
      .then((buffer) => {
        if (!isCancelled) {
          setDecoded({ context, source, buffer });
        }
      })
      .catch((error) => console.warn('Failed to decode audio', error));

    return () => {
      isCancelled = true;
    };
  }, [context, source]);

  return decoded?.context === context && decoded.source === source
    ? decoded.buffer
    : null;
}

/** Selects the iOS playback category and activates the session. */
export async function activatePlaybackSession() {
  AudioManager.setSystemOptions({
    ios: { category: 'playback', mode: 'default', options: [] },
  });
  await AudioManager.setAudioSessionActivity(true);
}
