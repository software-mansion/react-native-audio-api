import { useEffect, useMemo, useState } from 'react';
import { Animated, Easing, PanResponder } from 'react-native';
import type { GestureResponderHandlers } from 'react-native';

export function formatTime(seconds: number): string {
  if (!Number.isFinite(seconds) || seconds < 0) {
    return '0:00';
  }
  const h = Math.floor(seconds / 3600);
  const m = Math.floor((seconds % 3600) / 60);
  const s = Math.floor(seconds % 60);
  if (h > 0) {
    return `${h}:${m.toString().padStart(2, '0')}:${s.toString().padStart(2, '0')}`;
  } else {
    return `${m}:${s.toString().padStart(2, '0')}`;
  }
}

export function timeFromLocationX(
  locationX: number,
  trackWidth: number,
  durationSeconds: number
): number {
  if (trackWidth <= 0 || durationSeconds <= 0) {
    return 0;
  }
  const pct = Math.max(0, Math.min(1, locationX / trackWidth));
  return pct * durationSeconds;
}

export type TrackScrubTarget = {
  duration: number;
  trackWidth: number;
  seekToTime: (seconds: number) => void;
};

type TrackScrubHandlers = {
  onScrubStart: () => void;
  onScrubMove: (seconds: number) => void;
  onScrubEnd: () => void;
};

export function createTrackScrubber(handlers: TrackScrubHandlers): {
  panHandlers: GestureResponderHandlers;
  setTarget: (next: TrackScrubTarget) => void;
} {
  let target: TrackScrubTarget = {
    duration: 0,
    trackWidth: 0,
    seekToTime: () => {},
  };
  let grantX = 0;

  const timeAt = (dx: number) =>
    timeFromLocationX(grantX + dx, target.trackWidth, target.duration);

  const responder = PanResponder.create({
    // A position on the track maps to no time while the duration is
    // unknown (a live stream), so the track does not take the gesture.
    onStartShouldSetPanResponder: () => target.duration > 0,
    onMoveShouldSetPanResponder: () => target.duration > 0,
    onPanResponderTerminationRequest: () => false,
    onPanResponderGrant: (event) => {
      grantX = event.nativeEvent.locationX;
      handlers.onScrubStart();
      handlers.onScrubMove(timeAt(0));
    },
    onPanResponderMove: (_event, { dx }) => handlers.onScrubMove(timeAt(dx)),
    onPanResponderRelease: (_event, { dx }) => {
      target.seekToTime(timeAt(dx));
      handlers.onScrubEnd();
    },
    onPanResponderTerminate: () => handlers.onScrubEnd(),
  });

  return {
    panHandlers: responder.panHandlers,
    setTarget: (next: TrackScrubTarget) => {
      target = next;
    },
  };
}

export function useExpandableTrackHeight(
  trackBarHeight: number,
  trackBarHeightPressed: number,
  trackBarAnimMs: number
) {
  const [height] = useState(() => new Animated.Value(trackBarHeight));

  return useMemo(() => {
    const animateTo = (toValue: number) => {
      Animated.timing(height, {
        toValue,
        duration: trackBarAnimMs,
        useNativeDriver: false,
      }).start();
    };

    return {
      animatedStyle: {
        height,
        borderRadius: Animated.divide(height, 2),
      },
      expand: () => animateTo(trackBarHeightPressed),
      collapse: () => animateTo(trackBarHeight),
    };
  }, [height, trackBarHeight, trackBarHeightPressed, trackBarAnimMs]);
}

export function useBufferingSweep(
  isBuffering: boolean,
  trackWidth: number,
  sweepWidthRatio: number,
  sweepDurationMs: number
) {
  const [sweepProgress] = useState(() => new Animated.Value(0));

  useEffect(() => {
    if (!isBuffering) {
      return;
    }

    const sweep = Animated.loop(
      Animated.timing(sweepProgress, {
        toValue: 1,
        duration: sweepDurationMs,
        easing: Easing.inOut((t) => Easing.quad(t)),
        useNativeDriver: true,
      })
    );
    sweep.start();

    return () => {
      sweep.stop();
      sweepProgress.setValue(0);
    };
  }, [isBuffering, sweepDurationMs, sweepProgress]);

  const sweepWidth = trackWidth * sweepWidthRatio;

  return {
    width: sweepWidth,
    transform: [
      {
        // oxlint-disable-next-line react/refs -- reads the Animated.Value above, not a ref
        translateX: sweepProgress.interpolate({
          inputRange: [0, 1],
          outputRange: [-sweepWidth, trackWidth],
        }),
      },
    ],
  };
}
