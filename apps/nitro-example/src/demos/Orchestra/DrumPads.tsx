import { useEffect, useMemo, useRef } from 'react';
import type { FC } from 'react';
import { AnimationCurve, Text, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';

import { colors, layout } from '../../styles';
import {
  DRUM_PIECES,
  drumPieceFor,
} from '../../../../common-app/orchestra-server/drumKit';
import type { DrumPiece } from '../../../../common-app/orchestra-server/drumKit';
import { DRUM_ROW_ORDER } from './NoteRoll';
import type { NoteListener, PartNote } from './Scheduler';
import type { ScorePart } from './protocol';

interface DrumPadsProps {
  notes: readonly PartNote[];
  parts: readonly ScorePart[];
  subscribeToNotes: (listener: NoteListener) => () => void;
}

const PAD_HEIGHT = 56;
const FADE_MS = 160;
const POP_SCALE = 1.08;

/** One pad per kit piece this phone plays, lit on every hit; kick first. */
const DrumPads: FC<DrumPadsProps> = ({ notes, parts, subscribeToNotes }) => {
  const pads = useMemo(() => {
    const colorOf = new Map<DrumPiece, string>();
    for (const note of notes) {
      const piece = note.timbre === 'kit' ? drumPieceFor(note.midi) : null;
      if (piece && !colorOf.has(piece)) {
        colorOf.set(piece, parts[note.partIndex]?.color ?? colors.blue);
      }
    }
    return [...DRUM_ROW_ORDER]
      .reverse()
      .filter((piece) => colorOf.has(piece))
      .map((piece) => ({ piece, color: colorOf.get(piece)! }));
  }, [notes, parts]);

  if (pads.length === 0) {
    return null;
  }
  return (
    <View layout={{ flexDirection: 'row', gap: layout.spacing }}>
      {pads.map(({ piece, color }) => (
        <Pad
          key={piece}
          piece={piece}
          color={color}
          subscribeToNotes={subscribeToNotes}
        />
      ))}
    </View>
  );
};

interface PadProps {
  piece: DrumPiece;
  color: string;
  subscribeToNotes: (listener: NoteListener) => () => void;
}

const Pad: FC<PadProps> = ({ piece, color, subscribeToNotes }) => {
  const padRef = useRef<ViewRef>(null);
  const glowRef = useRef<ViewRef>(null);

  useEffect(
    () =>
      subscribeToNotes((cue) => {
        const pad = padRef.current;
        const glow = glowRef.current;
        if (
          !pad ||
          !glow ||
          cue.timbre !== 'kit' ||
          drumPieceFor(cue.midi) !== piece
        ) {
          return;
        }
        glow.opacity = 1;
        pad.setScale(POP_SCALE, POP_SCALE, 1);
        pad
          .animate(FADE_MS / 1000, AnimationCurve.Linear, () => {
            glow.opacity = 0;
            pad.setScale(1, 1, 1);
          })
          .startAnimation();
      }),
    [subscribeToNotes, piece]
  );

  return (
    <View
      ref={padRef}
      layout={{
        flex: 1,
        height: PAD_HEIGHT,
        borderWidth: 2,
        alignItems: 'center',
        justifyContent: 'center',
        overflow: 'hidden',
      }}
      style={{
        cornerRadius: 12,
        borderColor: color,
        background: colors.surface,
      }}
    >
      <View
        ref={glowRef}
        layout={{ position: 'absolute', top: 0, right: 0, bottom: 0, left: 0 }}
        style={{ background: color, opacity: 0 }}
      />
      <Text
        fontSize={13}
        fontWeight="semibold"
        color={colors.textPrimary}
        numberOfLines={1}
        layout={{ paddingHorizontal: 4 }}
      >
        {DRUM_PIECES[piece].label}
      </Text>
    </View>
  );
};

export default DrumPads;
