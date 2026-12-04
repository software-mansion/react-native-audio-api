import { memo, useEffect, useLayoutEffect, useRef, useState } from 'react';
import type { FC, MutableRefObject } from 'react';
import { ScrollView, ScrollViewContent, Text, View } from 'nitro-ui-renderer';
import type {
  AudioBufferSourceNode,
  AudioParam,
  PannerNode,
} from 'nitro-audio-api';

import {
  Button,
  Container,
  ProgressBar,
  SegmentedControl,
  Slider,
  type SegmentedControlOption,
} from '../../components';
import { colors, layout, typography } from '../../styles';
import { useAudioContext, useDecodedAudio } from '../../utils/audio';

const MUSIC_URL =
  'https://docs.swmansion.com/react-native-audio-api/audio/music/example-music-02.mp3';

const ORBIT_RADIUS = 2;
const VIEW_SIZE = 220;
const VIEW_SCALE = VIEW_SIZE / 2 / 4.5;
const SPEAKER_SIZE = 32;

type Mode = 'figureEight' | 'guided';

const modeOptions: SegmentedControlOption<Mode>[] = [
  { value: 'figureEight', label: 'Figure 8' },
  { value: 'guided', label: 'Guided test' },
];

type Vec3 = { x: number; y: number; z: number };

type Pose = {
  position: Vec3;
  /** Defaults to facing the listener, which keeps the cone fully open. */
  orientation?: Vec3;
};

type GuidedStep = {
  title: string;
  expect: string;
  durationSeconds: number;
  pose: (progress: number) => Pose;
};

const at = (x: number, y: number, z: number): Pose => ({
  position: { x, y, z },
});

const facingAway = (angle: number): Pose => ({
  position: { x: 0, y: 0, z: -ORBIT_RADIUS },
  orientation: { x: Math.sin(angle), y: 0, z: Math.cos(angle) },
});

const GUIDED_STEPS: GuidedStep[] = [
  {
    title: 'In front',
    expect: 'Equally loud in both ears',
    durationSeconds: 4,
    pose: () => at(0, 0, -ORBIT_RADIUS),
  },
  {
    title: 'Left',
    expect: 'Only in the left ear',
    durationSeconds: 4,
    pose: () => at(-ORBIT_RADIUS, 0, 0),
  },
  {
    title: 'Right',
    expect: 'Only in the right ear',
    durationSeconds: 4,
    pose: () => at(ORBIT_RADIUS, 0, 0),
  },
  {
    title: 'Sweep',
    expect: 'Glides smoothly from the left ear to the right ear',
    durationSeconds: 6,
    pose: (p) => {
      const angle = Math.PI * (p - 0.5);
      return at(
        ORBIT_RADIUS * Math.sin(angle),
        0,
        -ORBIT_RADIUS * Math.cos(angle)
      );
    },
  },
  {
    title: 'Fly away',
    expect: 'Fades out while staying centred',
    durationSeconds: 5,
    pose: (p) => at(0, 0, -ORBIT_RADIUS - 14 * p),
  },
  {
    title: 'Come back',
    expect: 'Fades back in while staying centred',
    durationSeconds: 5,
    pose: (p) => at(0, 0, -ORBIT_RADIUS - 14 * (1 - p)),
  },
  {
    title: 'Turn away',
    expect: 'Gets quieter as the speaker turns its back to you',
    durationSeconds: 5,
    pose: (p) => facingAway(Math.PI * p),
  },
  {
    title: 'Turn back',
    expect: 'Gets louder as the speaker faces you again',
    durationSeconds: 5,
    pose: (p) => facingAway(Math.PI * (1 - p)),
  },
];

const FIGURE_EIGHT_CENTRE_Z = -2.5;

/** A figure 8 lying in front of the head, one loop on each side. */
const figureEightPose = (angle: number): Pose =>
  at(
    2.5 * Math.sin(angle),
    0,
    FIGURE_EIGHT_CENTRE_Z + 1.5 * Math.sin(2 * angle)
  );

const figureEightOutline = Array.from({ length: 48 }, (_, i) => {
  const { x, z } = figureEightPose((2 * Math.PI * i) / 48).position;
  return { x, z };
});

/** Degrees in the horizontal plane: 0 in front, -90 left, 90 right, ±180 behind. */
const azimuthOf = ({ x, z }: Vec3) => (Math.atan2(x, -z) * 180) / Math.PI;

/**
 * Equal-power panning folds the back half onto the front, so behind sounds
 * centred.
 */
const expectedBalance = (position: Vec3) => {
  const azimuth = azimuthOf(position);
  const folded =
    azimuth > 90 ? 180 - azimuth : azimuth < -90 ? -180 - azimuth : azimuth;
  return folded / 90;
};

const describeFigureEightPosition = (position: Vec3) => {
  const azimuth = azimuthOf(position);
  const loudness = position.z > FIGURE_EIGHT_CENTRE_Z ? 'louder' : 'quieter';
  if (Math.abs(azimuth) < 15) {
    return 'Crossing the middle: centred';
  }
  return `${azimuth < 0 ? 'Left' : 'Right'} side, getting ${loudness}`;
};

const facingOf = ({ position, orientation }: Pose): Vec3 =>
  orientation ?? { x: -position.x, y: -position.y, z: -position.z };

/** 0 when the speaker points straight at the listener, 180 when away. */
const angleFromListener = (pose: Pose) => {
  const facing = facingOf(pose);
  const { position } = pose;
  const cosine =
    -(facing.x * position.x + facing.y * position.y + facing.z * position.z) /
    (Math.hypot(facing.x, facing.y, facing.z) *
      Math.hypot(position.x, position.y, position.z));
  return (Math.acos(Math.min(Math.max(cosine, -1), 1)) * 180) / Math.PI;
};

const describeFacing = (pose: Pose) => {
  const angle = angleFromListener(pose);
  if (angle < 10) {
    return 'Speaker points at you';
  }
  if (angle > 170) {
    return 'Speaker points away from you';
  }
  return `Speaker turned ${Math.round(angle)}° away from you`;
};

/**
 * How quickly the panner glides to each new pose, in seconds. Assigning
 * `.value` once per animation frame steps the gains ~60 times a second, which
 * is heard as a buzz at the frame rate.
 */
const POSE_SMOOTHING_SECONDS = 0.03;
/**
 * How far the animation clock may run past `currentTime`. The audio clock
 * stands still for whole output buffers and then jumps (up to ~50 ms on some
 * Android devices), so the animation carries it forward with wall time in
 * between; the cap freezes the motion if audio stalls instead of drifting.
 */
const CLOCK_LEAD_CAP_SECONDS = 0.1;

const applyPose = (panner: PannerNode, pose: Pose, now: number) => {
  const { position } = pose;
  const facing = facingOf(pose);
  const glide = (param: AudioParam, value: number) =>
    param.setTargetAtTime(value, now, POSE_SMOOTHING_SECONDS);
  glide(panner.positionX, position.x);
  glide(panner.positionY, position.y);
  glide(panner.positionZ, position.z);
  glide(panner.orientationX, facing.x);
  glide(panner.orientationY, facing.y);
  glide(panner.orientationZ, facing.z);
};

const METER_SIZE = 12;

const MeterLabel: FC<{ children: string }> = ({ children }) => (
  <Text color={colors.textMuted} fontSize={12}>
    {children}
  </Text>
);

const BalanceMeter: FC<{ balance: number }> = ({ balance }) => (
  <View>
    <View
      layout={{
        flexDirection: 'row',
        justifyContent: 'space-between',
        marginBottom: 4,
      }}
    >
      <MeterLabel>L</MeterLabel>
      <MeterLabel>centre</MeterLabel>
      <MeterLabel>R</MeterLabel>
    </View>
    <View
      layout={{ height: METER_SIZE, justifyContent: 'center' }}
      style={{ cornerRadius: METER_SIZE / 2, background: colors.track }}
    >
      <View
        layout={{ position: 'absolute', left: '50%', width: 1, height: '100%' }}
        style={{ background: colors.textMuted }}
      />
      <View
        layout={{
          position: 'absolute',
          left: `${((balance + 1) / 2) * 100}%`,
          width: METER_SIZE,
          height: METER_SIZE,
          marginLeft: -METER_SIZE / 2,
        }}
        style={{ cornerRadius: METER_SIZE / 2, background: colors.yellow }}
      />
    </View>
  </View>
);

const toViewPoint = ({ x, z }: { x: number; z: number }) => {
  const clamp = (value: number) => Math.min(Math.max(value, 0), VIEW_SIZE);
  return {
    left: clamp(VIEW_SIZE / 2 + x * VIEW_SCALE),
    top: clamp(VIEW_SIZE / 2 + z * VIEW_SCALE),
  };
};

/** The figure-8 outline never moves, so it is not re-rendered every frame. */
const FigureEightPath = memo(() => (
  <>
    {figureEightOutline.map((point, i) => {
      const pathPoint = toViewPoint(point);
      return (
        <View
          key={i}
          layout={{
            position: 'absolute',
            left: pathPoint.left - 1,
            top: pathPoint.top - 1,
            width: 2,
            height: 2,
          }}
          style={{ cornerRadius: 1, background: colors.textMuted }}
        />
      );
    })}
  </>
));

const HEAD_SIZE = 28;
const EAR_LABEL_OFFSET = -14;

const Head = memo(() => (
  <View
    layout={{
      position: 'absolute',
      left: VIEW_SIZE / 2 - HEAD_SIZE / 2,
      top: VIEW_SIZE / 2 - HEAD_SIZE / 2,
      width: HEAD_SIZE,
      height: HEAD_SIZE,
      alignItems: 'center',
    }}
    style={{ cornerRadius: HEAD_SIZE / 2, background: colors.textSecondary }}
  >
    <View
      layout={{ position: 'absolute', top: -6, width: 8, height: 8 }}
      style={{ cornerRadius: 4, background: colors.textSecondary }}
    />
    <Text
      color={colors.textPrimary}
      fontSize={12}
      layout={{ position: 'absolute', left: EAR_LABEL_OFFSET, top: 6 }}
    >
      L
    </Text>
    <Text
      color={colors.textPrimary}
      fontSize={12}
      layout={{ position: 'absolute', right: EAR_LABEL_OFFSET, top: 6 }}
    >
      R
    </Text>
  </View>
));

const TopDownView: FC<{ pose: Pose; showPath: boolean }> = ({
  pose,
  showPath,
}) => {
  const facing = facingOf(pose);
  const facingDegrees = (Math.atan2(facing.x, -facing.z) * 180) / Math.PI;
  const { left, top } = toViewPoint(pose.position);
  return (
    <View
      layout={{ alignSelf: 'center', width: VIEW_SIZE, height: VIEW_SIZE }}
      style={{ cornerRadius: layout.cardRadius, background: colors.surface }}
    >
      {showPath && <FigureEightPath />}
      <Head />
      {/*
        Moved by a transform, so a frame costs no layout pass. The turn is on
        an inner view: one view's translation and rotation would depend on the
        order the platform applies them in.
      */}
      <View
        layout={{
          position: 'absolute',
          left: -SPEAKER_SIZE / 2,
          top: -SPEAKER_SIZE / 2,
          width: SPEAKER_SIZE,
          height: SPEAKER_SIZE,
        }}
        style={{ translateX: left, translateY: top }}
      >
        <View
          layout={{
            width: SPEAKER_SIZE,
            height: SPEAKER_SIZE,
            alignItems: 'center',
            justifyContent: 'center',
          }}
          style={{ rotate: facingDegrees }}
        >
          <View
            layout={{ position: 'absolute', top: 0, width: 4, height: 10 }}
            style={{ cornerRadius: 2, background: colors.yellow }}
          />
          <View
            layout={{ width: 14, height: 14 }}
            style={{ cornerRadius: 7, background: colors.yellow }}
          />
        </View>
      </View>
      <Text
        color={colors.textMuted}
        fontSize={10}
        layout={{ position: 'absolute', bottom: 4, alignSelf: 'center' }}
      >
        top-down, front is up · pointer = where the speaker points
      </Text>
    </View>
  );
};

/** What the screen shows for one moment of the animation. */
interface Frame {
  pose: Pose;
  mode: Mode;
  stepIndex: number;
  stepProgress: number;
}

/** Receives, from the loop, the frame the listener is hearing right now. */
type FrameSink = (frame: Frame) => void;

interface LivePanelProps {
  sinkRef: MutableRefObject<FrameSink | null>;
  isPlaying: boolean;
  mode: Mode;
  stepIndex: number;
}

/**
 * Everything that changes every animation frame. It holds the per-frame state
 * itself, so a frame re-renders only these readouts instead of the whole
 * screen, which kept the JS thread at ~20 fps on a mid-range Android phone.
 */
const LivePanel: FC<LivePanelProps> = ({
  sinkRef,
  isPlaying,
  mode: selectedMode,
  stepIndex: selectedStepIndex,
}) => {
  const [frame, setFrame] = useState<Frame>({
    pose: at(0, 0, -ORBIT_RADIUS),
    mode: selectedMode,
    stepIndex: selectedStepIndex,
    stepProgress: 0,
  });

  useLayoutEffect(() => {
    sinkRef.current = setFrame;
    return () => {
      sinkRef.current = null;
    };
  }, [sinkRef]);

  // While playing, the loop delivers mode and step changes once they are heard.
  useEffect(() => {
    if (!isPlaying) {
      setFrame((current) => ({
        ...current,
        mode: selectedMode,
        stepIndex: selectedStepIndex,
        stepProgress: 0,
      }));
    }
  }, [isPlaying, selectedMode, selectedStepIndex]);

  const { pose, mode, stepIndex, stepProgress } = frame;
  const step = GUIDED_STEPS[stepIndex];
  const expectation =
    mode === 'figureEight'
      ? describeFigureEightPosition(pose.position)
      : step.expect;

  return (
    <>
      {mode === 'guided' && (
        <View layout={{ gap: 8 }}>
          <Text {...typography.sectionTitle}>
            {`Step ${stepIndex + 1}/${GUIDED_STEPS.length}: ${step.title}`}
          </Text>
          <ProgressBar progress={stepProgress} />
        </View>
      )}

      <View>
        <Text {...typography.caption}>YOU SHOULD HEAR</Text>
        <Text
          color={colors.yellow}
          fontSize={18}
          fontWeight="semibold"
          layout={{ marginTop: 4, minHeight: 48 }}
        >
          {expectation}
        </Text>
        <Text
          color={colors.textSecondary}
          fontSize={14}
          layout={{ marginTop: 4 }}
        >
          {describeFacing(pose)}
        </Text>
      </View>
      <BalanceMeter balance={expectedBalance(pose.position)} />
      <TopDownView pose={pose} showPath={mode === 'figureEight'} />
    </>
  );
};

const PannerNodeExample: FC = () => {
  const [isPlaying, setIsPlaying] = useState(false);
  const [mode, setMode] = useState<Mode>('figureEight');
  const [periodSeconds, setPeriodSeconds] = useState(8);
  const [stepIndex, setStepIndex] = useState(0);
  const frameSinkRef = useRef<FrameSink | null>(null);

  const audioContext = useAudioContext();
  const musicBuffer = useDecodedAudio(audioContext, MUSIC_URL);
  const sourceRef = useRef<AudioBufferSourceNode | null>(null);
  const pannerRef = useRef<PannerNode | null>(null);
  const frameRef = useRef<number | null>(null);

  const settingsRef = useRef({ mode, periodSeconds });
  settingsRef.current = { mode, periodSeconds };
  const pathAngleRef = useRef(0);
  const guidedRef = useRef({ index: 0, startTime: 0 });
  /** Animation clock: `currentTime` carried forward between buffer jumps. */
  const lastTimeRef = useRef(0);
  const lastWallTimeRef = useRef(0);
  /** Recent frames by animation time, oldest first, still waiting to be heard. */
  const pendingFramesRef = useRef<{ time: number; frame: Frame }[]>([]);

  useEffect(
    () => () => {
      if (frameRef.current !== null) {
        cancelAnimationFrame(frameRef.current);
      }
      sourceRef.current?.disconnect();
      pannerRef.current?.disconnect();
    },
    []
  );

  const goToStep = (index: number) => {
    const wrapped = (index + GUIDED_STEPS.length) % GUIDED_STEPS.length;
    guidedRef.current = { index: wrapped, startTime: lastTimeRef.current };
    setStepIndex(wrapped);
  };

  const tick = () => {
    const panner = pannerRef.current;
    if (!panner) {
      return;
    }
    const wallTime = performance.now() / 1000;
    const wallElapsed = wallTime - lastWallTimeRef.current;
    lastWallTimeRef.current = wallTime;
    const audioTime = audioContext.currentTime;
    const now = Math.max(
      lastTimeRef.current,
      audioTime,
      Math.min(
        lastTimeRef.current + wallElapsed,
        audioTime + CLOCK_LEAD_CAP_SECONDS
      )
    );
    const elapsed = now - lastTimeRef.current;
    lastTimeRef.current = now;

    const settings = settingsRef.current;
    let nextPose: Pose;
    let progress = 0;
    if (settings.mode === 'figureEight') {
      pathAngleRef.current += (2 * Math.PI * elapsed) / settings.periodSeconds;
      nextPose = figureEightPose(pathAngleRef.current);
    } else {
      let step = GUIDED_STEPS[guidedRef.current.index];
      if (now - guidedRef.current.startTime >= step.durationSeconds) {
        goToStep(guidedRef.current.index + 1);
        step = GUIDED_STEPS[guidedRef.current.index];
      }
      progress = Math.min(
        (now - guidedRef.current.startTime) / step.durationSeconds,
        1
      );
      nextPose = step.pose(progress);
    }

    applyPose(panner, nextPose, now);

    // The pose scheduled at `now` reaches the speaker `outputLatency` later
    // (far more on Android than on iOS) and the glide trails it by
    // about one time constant, so the screen shows the frame heard right now.
    const pending = pendingFramesRef.current;
    pending.push({
      time: now,
      frame: {
        pose: nextPose,
        mode: settings.mode,
        stepIndex: guidedRef.current.index,
        stepProgress: progress,
      },
    });
    const audibleTime =
      now - audioContext.outputLatency - POSE_SMOOTHING_SECONDS;
    while (pending.length > 1 && pending[1].time <= audibleTime) {
      pending.shift();
    }
    frameSinkRef.current?.(pending[0].frame);
    frameRef.current = requestAnimationFrame(tick);
  };

  const start = () => {
    if (!musicBuffer) {
      return;
    }
    const source = audioContext.createBufferSource();
    source.buffer = musicBuffer;
    source.loop = true;

    const panner = audioContext.createPanner();
    panner.distanceModel = 'inverse';
    panner.refDistance = 1;
    panner.rolloffFactor = 1;
    panner.coneInnerAngle = 60;
    panner.coneOuterAngle = 180;
    panner.coneOuterGain = 0.1;

    source.connect(panner);
    panner.connect(audioContext.destination);
    sourceRef.current = source;
    pannerRef.current = panner;

    lastTimeRef.current = audioContext.currentTime;
    lastWallTimeRef.current = performance.now() / 1000;
    pendingFramesRef.current = [];
    goToStep(0);
    source.start();
    frameRef.current = requestAnimationFrame(tick);
  };

  const stop = () => {
    if (frameRef.current !== null) {
      cancelAnimationFrame(frameRef.current);
      frameRef.current = null;
    }
    sourceRef.current?.stop();
    sourceRef.current?.disconnect();
    pannerRef.current?.disconnect();
    sourceRef.current = null;
    pannerRef.current = null;
  };

  const handlePlayPause = () => {
    if (isPlaying) {
      stop();
    } else {
      start();
    }
    setIsPlaying((prev) => !prev);
  };

  const selectMode = (next: Mode) => {
    setMode(next);
    goToStep(0);
  };

  return (
    <Container>
      <ScrollView layout={{ flex: 1 }}>
        <ScrollViewContent
          layout={{ gap: 16, paddingTop: layout.spacing, paddingBottom: 40 }}
        >
          <Text {...typography.hint}>
            Use headphones. Only left/right balance and loudness are rendered.
          </Text>
          <SegmentedControl
            options={modeOptions}
            value={mode}
            onChange={selectMode}
          />
          <Button
            onPress={handlePlayPause}
            title={
              !musicBuffer ? 'Loading music…' : isPlaying ? 'Stop' : 'Play'
            }
            disabled={!musicBuffer}
          />

          <LivePanel
            sinkRef={frameSinkRef}
            isPlaying={isPlaying}
            mode={mode}
            stepIndex={stepIndex}
          />

          {mode === 'figureEight' ? (
            <Slider
              label="Lap (s)"
              value={periodSeconds}
              onValueChange={setPeriodSeconds}
              min={4}
              max={16}
              step={0.5}
            />
          ) : (
            <View
              layout={{
                flexDirection: 'row',
                flexWrap: 'wrap',
                justifyContent: 'center',
                gap: 8,
              }}
            >
              <Button
                title="Previous"
                onPress={() => goToStep(stepIndex - 1)}
                minWidth={0}
              />
              <Button
                title="Repeat"
                onPress={() => goToStep(stepIndex)}
                minWidth={0}
              />
              <Button
                title="Next"
                onPress={() => goToStep(stepIndex + 1)}
                minWidth={0}
              />
            </View>
          )}
        </ScrollViewContent>
      </ScrollView>
    </Container>
  );
};

export default PannerNodeExample;
