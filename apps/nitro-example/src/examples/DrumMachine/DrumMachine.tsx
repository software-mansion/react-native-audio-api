import {
  useCallback,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import type { FC, MutableRefObject } from 'react';
import { AnimationCurve, Text, View } from 'nitro-ui-renderer';
import type { ViewRef } from 'nitro-ui-renderer';
import { decodeAudioData } from 'nitro-audio-api';
import type { AudioBuffer, AudioContext } from 'nitro-audio-api';

import { hiHatSample, kickSample, snareSample } from '../../assets/audio';
import { Container, ControlsSheet } from '../../components';
import { colors } from '../../styles';
import { useWindowSize } from '../../ui/useWindowSize';
import Clap from '../../utils/soundEngines/Clap';
import HiHat from '../../utils/soundEngines/HiHat';
import Kick from '../../utils/soundEngines/Kick';
import playSample from '../../utils/soundEngines/playSample';
import usePlayer, {
  type InstrumentName,
  type PlayingInstruments,
} from '../../utils/usePlayer';
import CenterDisc from './CenterDisc';
import { getSequencerGeometry, numBeats } from './constants';
import DrumMachineControls from './DrumMachineControls';
import { useDrumMachine } from './useDrumMachine';
import type { SoundSource } from './useDrumMachine';
import Grid from './Grid';
import NotesHighlight from './NotesHighlight';
import PatternShape from './PatternShape';
import StepTargets from './StepTargets';
import { useAnimationFrame } from './useAnimationFrame';

type DrumVoice = 'kick' | 'clap' | 'hi-hat';
type SampleBuffers = Record<DrumVoice, AudioBuffer>;

/**
 * Acoustic samples per sequencer voice; the `clap` ring plays a snare in sample
 * mode.
 */
const sampleSources: Record<DrumVoice, string> = {
  'kick': kickSample,
  'clap': snareSample,
  'hi-hat': hiHatSample,
};

function isDrumVoice(name: InstrumentName): name is DrumVoice {
  return name in sampleSources;
}

async function decodeSamples(): Promise<SampleBuffers> {
  const voices = Object.keys(sampleSources) as DrumVoice[];
  const buffers = await Promise.all(
    voices.map((voice) => decodeAudioData(sampleSources[voice]))
  );

  return Object.fromEntries(
    voices.map((voice, index) => [voice, buffers[index]])
  ) as SampleBuffers;
}

interface TempoReadoutProps {
  bpm: number;
  isPlaying: boolean;
  playingInstruments: MutableRefObject<PlayingInstruments>;
}

const kickPulseSeconds = 0.025;
const kickPulseScale = 1.08;

const TempoReadout: FC<TempoReadoutProps> = ({
  bpm,
  isPlaying,
  playingInstruments,
}) => {
  const content = useRef<ViewRef>(null);
  const isPulsed = useRef(false);

  const setPulsed = (pulsed: boolean) => {
    const view = content.current;
    if (!view || pulsed === isPulsed.current) {
      return;
    }
    isPulsed.current = pulsed;
    const scale = pulsed ? kickPulseScale : 1;
    view
      .animate(kickPulseSeconds, AnimationCurve.EaseInOut, () =>
        view.setScale(scale, scale, 1)
      )
      .startAnimation();
  };

  useAnimationFrame(
    () => setPulsed(Boolean(playingInstruments.current.kick)),
    isPlaying
  );

  useEffect(() => {
    if (!isPlaying) {
      setPulsed(false);
    }
  });

  return (
    <View
      isUserInteractionEnabled={false}
      layout={{
        position: 'absolute',
        left: 0,
        right: 0,
        top: 0,
        bottom: 0,
        alignItems: 'center',
        justifyContent: 'center',
      }}
    >
      <View ref={content} layout={{ alignItems: 'center' }}>
        <Text fontSize={44} color={colors.textPrimary}>
          {String(bpm)}
        </Text>
        <Text fontSize={11} fontWeight="semibold" color={colors.textMuted}>
          BPM
        </Text>
      </View>
    </View>
  );
};

const DrumMachine: FC = () => {
  const [state, actions] = useDrumMachine();
  const { bpm, patterns, isPlaying, soundSource } = state;
  const [controlsHeight, setControlsHeight] = useState(0);

  const soundSourceRef = useRef<SoundSource>(soundSource);
  const sampleBuffersRef = useRef<SampleBuffers | null>(null);

  useLayoutEffect(() => {
    soundSourceRef.current = soundSource;
  }, [soundSource]);

  useEffect(() => {
    let isMounted = true;

    decodeSamples().then((buffers) => {
      if (isMounted) {
        sampleBuffersRef.current = buffers;
      }
    });

    return () => {
      isMounted = false;
    };
  }, []);

  /**
   * Reads the sound source and the decoded samples through refs, so switching
   * between synth and samples takes effect on the next hit without restarting
   * the loop (`usePlayer` recreates its context whenever `setup` changes).
   */
  const setupPlayer = useCallback((audioContext: AudioContext) => {
    const synth: Record<DrumVoice, { play: (time: number) => void }> = {
      'kick': new Kick(audioContext),
      'clap': new Clap(audioContext),
      'hi-hat': new HiHat(audioContext),
    };

    const playNote = (name: InstrumentName, time: number) => {
      if (!isDrumVoice(name)) {
        return;
      }

      const samples = sampleBuffersRef.current;
      if (soundSourceRef.current === 'samples' && samples) {
        playSample(audioContext, samples[name], time);
      } else {
        synth[name].play(time);
      }
    };

    return { playNote };
  }, []);

  const player = usePlayer({
    bpm,
    patterns,
    notesPerBeat: 2,
    numBeats,
    setup: setupPlayer,
  });

  const { play, stop } = player;
  useEffect(() => {
    if (isPlaying) {
      play();
    } else {
      stop();
    }
  }, [isPlaying, play, stop]);

  const windowSize = useWindowSize();
  const size = Math.min(windowSize.width, windowSize.height);
  const geometry = useMemo(() => getSequencerGeometry(size), [size]);

  return (
    <Container disablePadding>
      <View
        layout={{
          flex: 1,
          justifyContent: 'center',
          paddingBottom: controlsHeight,
        }}
      >
        <View layout={{ width: size, height: size }}>
          <Grid geometry={geometry} />
          {patterns.map((pattern) => (
            <PatternShape
              key={pattern.instrumentName}
              pattern={pattern}
              geometry={geometry}
            />
          ))}
          <CenterDisc geometry={geometry} />
          {player.isPlaying && (
            <NotesHighlight
              geometry={geometry}
              progress={player.progress}
              playingStep={player.playingStep}
              playingInstruments={player.playingInstruments}
            />
          )}
          <TempoReadout
            bpm={bpm}
            isPlaying={player.isPlaying}
            playingInstruments={player.playingInstruments}
          />
          <StepTargets
            geometry={geometry}
            onPatternChange={actions.toggleStep}
          />
        </View>
      </View>
      <ControlsSheet onCoveredHeightChange={setControlsHeight}>
        <DrumMachineControls state={state} actions={actions} />
      </ControlsSheet>
    </Container>
  );
};

export default DrumMachine;
