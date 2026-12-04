import { useCallback, useEffect, useRef, useState } from 'react';
import { Text, useSafeAreaInsets, View } from 'nitro-ui-renderer';

import { AppIcon, Container } from '../../components';
import { colors, layout, typography } from '../../styles';
import { Pressable } from '../../ui/Pressable';
import { useWindowSize } from '../../ui/useWindowSize';
import { useAudioContext } from '../../utils/audio';
import Keyboard from './Keyboard';
import KeyboardOverview from './KeyboardOverview';
import { KeyboardScroll } from './keyboardScroll';
import {
  keyboardWidth,
  noteFrequency,
  noteName,
  octaveAtOffset,
  octaves,
  octaveScrollOffset,
  pianoKeys,
  whiteKeyWidth,
} from './keys';
import PianoNote from './PianoNote';
import { loadSamples, sampledMidis, type SampleMap } from './samples';
import ScorePlayback from './ScorePlayback';
import { type ScoreNote, usePianoDevApi } from './usePianoDevApi';

const initialOctave = 4;
const readoutFontSize = 76;
/** A character's share of the font size, for fitting the readout to one line. */
const readoutCharacterWidth = 0.6;
const stepperButtonSize = 32;

interface OctaveStepperProps {
  octave: number;
  onStep: (direction: 1 | -1) => void;
}

/**
 * Shows the octave at the left edge of the keyboard and steps to its
 * neighbours.
 */
function OctaveStepper({ octave, onStep }: OctaveStepperProps) {
  return (
    <View
      layout={{
        flexDirection: 'row',
        alignItems: 'center',
        justifyContent: 'center',
        gap: layout.spacing,
      }}
    >
      <Pressable
        onPress={() => onStep(-1)}
        layout={stepperButtonLayout}
        style={{ rotate: 180 }}
      >
        <AppIcon name="chevron-right" size={18} color={colors.textSecondary} />
      </Pressable>
      <Text
        {...typography.hint}
        textAlign="center"
        layout={{ minWidth: 72 }}
      >{`Octave ${octave}`}</Text>
      <Pressable onPress={() => onStep(1)} layout={stepperButtonLayout}>
        <AppIcon name="chevron-right" size={18} color={colors.textSecondary} />
      </Pressable>
    </View>
  );
}

const stepperButtonLayout = {
  width: stepperButtonSize,
  height: stepperButtonSize,
  alignItems: 'center',
  justifyContent: 'center',
} as const;

function Piano() {
  const audioContext = useAudioContext();
  const samplesRef = useRef<SampleMap>(new Map());
  const notesRef = useRef(new Map<number, PianoNote>());

  const [scroll] = useState(() => {
    const keyboardScroll = new KeyboardScroll();
    keyboardScroll.jumpTo(octaveScrollOffset(initialOctave));
    return keyboardScroll;
  });
  useEffect(() => () => scroll.stopGlide(), [scroll]);

  // The keyboard spans the screen between the safe-area insets.
  const insets = useSafeAreaInsets();
  const viewportWidth = useWindowSize().width - insets.left - insets.right;
  const [octave, setOctave] = useState(initialOctave);

  const [pressedKeys, setPressedKeys] = useState<ReadonlySet<number>>(
    () => new Set()
  );
  /** Notes held together most recently, shown until the next key goes down. */
  const [lastChord, setLastChord] = useState<number[]>([]);
  const [loadedSamples, setLoadedSamples] = useState(0);

  useEffect(() => {
    loadSamples(audioContext, (midi, buffer) => {
      samplesRef.current.set(midi, buffer);
      setLoadedSamples((count) => count + 1);
    }).catch((error) => {
      console.warn('Piano: failed to load samples', error);
    });
  }, [audioContext]);

  /**
   * Keys can be held by a finger and by a scheduled score at once, so each key
   * counts its presses and stays lit until all of them are released.
   */
  const pressCounts = useRef(new Map<number, number>());

  const showKey = useCallback((midi: number) => {
    const counts = pressCounts.current;
    counts.set(midi, (counts.get(midi) ?? 0) + 1);
    setPressedKeys((keys) => new Set(keys).add(midi));
  }, []);

  const hideKey = useCallback((midi: number) => {
    const counts = pressCounts.current;
    const remaining = (counts.get(midi) ?? 1) - 1;

    if (remaining > 0) {
      counts.set(midi, remaining);
      return;
    }

    counts.delete(midi);
    setPressedKeys((keys) => {
      const next = new Set(keys);
      next.delete(midi);
      return next;
    });
  }, []);

  const onNoteOn = useCallback(
    (midi: number) => {
      let note = notesRef.current.get(midi);
      if (!note) {
        note = new PianoNote(audioContext, midi);
        notesRef.current.set(midi, note);
      }

      note.start(samplesRef.current);
      showKey(midi);
    },
    [audioContext, showKey]
  );

  const onNoteOff = useCallback(
    (midi: number) => {
      notesRef.current.get(midi)?.stop();
      hideKey(midi);
    },
    [hideKey]
  );

  useEffect(
    () => scroll.subscribe((offset) => setOctave(octaveAtOffset(offset))),
    [scroll]
  );

  const scrollToOctave = useCallback(
    (target: number) => {
      const maxOffset = Math.max(0, keyboardWidth - viewportWidth);
      scroll.glideTo(Math.min(maxOffset, octaveScrollOffset(target)));
    },
    [scroll, viewportWidth]
  );

  const focusKey = useCallback(
    (midi: number) => {
      const key = pianoKeys.find((pianoKey) => pianoKey.midi === midi);
      if (!key) {
        return;
      }

      const maxOffset = Math.max(0, keyboardWidth - viewportWidth);
      const centred = key.x + whiteKeyWidth / 2 - viewportWidth / 2;
      scroll.glideTo(Math.min(maxOffset, Math.max(0, centred)));
    },
    [scroll, viewportWidth]
  );

  /**
   * The score the app is playing on its own; falling notes and keyboard
   * following happen only for it.
   */
  const [playingScore, setPlayingScore] = useState<ScoreNote[] | null>(null);
  const onScoreEnd = useCallback(() => setPlayingScore(null), []);

  usePianoDevApi({
    audioContext,
    samplesRef,
    isReady: loadedSamples === sampledMidis.length,
    showKey,
    hideKey,
    focus: focusKey,
    onScoreStart: setPlayingScore,
    onScoreEnd,
  });

  const stepOctave = useCallback(
    (direction: 1 | -1) => {
      const next = Math.min(
        octaves[octaves.length - 1],
        Math.max(octaves[0], octave + direction)
      );
      scrollToOctave(next);
    },
    [octave, scrollToOctave]
  );

  useEffect(() => {
    if (pressedKeys.size > 0) {
      setLastChord([...pressedKeys].sort((a, b) => a - b));
    }
  }, [pressedKeys]);

  const isLoading = loadedSamples < sampledMidis.length;
  const hasPlayed = lastChord.length > 0;
  const readout = hasPlayed ? lastChord.map(noteName).join(' · ') : '–';
  // Keeps a wide chord on one line.
  const readoutWidth = viewportWidth - layout.screenPadding * 2;
  const fittedFontSize = Math.min(
    readoutFontSize,
    readoutWidth / (readout.length * readoutCharacterWidth)
  );

  return (
    <Container disablePadding>
      <View
        layout={{
          paddingHorizontal: layout.screenPadding,
          paddingBottom: layout.spacing,
          gap: layout.spacing,
        }}
      >
        <KeyboardOverview
          scroll={scroll}
          width={Math.max(0, viewportWidth - layout.screenPadding * 2)}
          viewportWidth={viewportWidth}
          pressedKeys={pressedKeys}
        />
        <OctaveStepper octave={octave} onStep={stepOctave} />
      </View>
      <View layout={{ flex: 1, overflow: 'hidden' }}>
        {playingScore ? (
          <ScorePlayback
            score={playingScore}
            scroll={scroll}
            viewportWidth={viewportWidth}
          />
        ) : (
          <View
            layout={{
              flex: 1,
              alignItems: 'center',
              justifyContent: 'center',
              paddingHorizontal: layout.screenPadding,
            }}
          >
            <Text fontSize={11} fontWeight="semibold" color={colors.textMuted}>
              {lastChord.length > 1 ? 'LAST CHORD' : 'LAST NOTE'}
            </Text>
            <Text
              fontSize={fittedFontSize}
              color={colors.textPrimary}
              numberOfLines={1}
            >
              {readout}
            </Text>
            <Text fontSize={14} color={colors.textMuted}>
              {isLoading
                ? `Loading piano samples ${loadedSamples} / ${sampledMidis.length}`
                : hasPlayed
                  ? `${lastChord
                      .map((midi) => noteFrequency(midi).toFixed(2))
                      .join(' · ')} Hz`
                  : 'Play a key'}
            </Text>
          </View>
        )}
      </View>
      <Keyboard
        scroll={scroll}
        pressedKeys={pressedKeys}
        onNoteOn={onNoteOn}
        onNoteOff={onNoteOff}
      />
    </Container>
  );
}

export default Piano;
