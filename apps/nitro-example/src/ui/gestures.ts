import { useEffect, useLayoutEffect, useMemo, useRef } from 'react';
import {
  GestureRecognizerState,
  LongPressGestureRecognizer,
  TapGestureRecognizer,
} from 'nitro-ui-renderer';

/**
 * Keeps the latest value for callbacks that outlive a render, such as a native
 * recognizer's.
 */
export function useLatest<T>(value: T) {
  const ref = useRef(value);
  useLayoutEffect(() => {
    ref.current = value;
  });
  return ref;
}

/**
 * A tap recognizer for a host view's `gestureRecognizers`, calling the latest
 * `onTap`.
 */
export function useTap(onTap: () => void) {
  const latest = useLatest(onTap);
  const gestures = useMemo(() => {
    const gesture = new TapGestureRecognizer();
    gesture.onTap = () => latest.current();
    return [gesture];
  }, [latest]);
  useEffect(
    () => () => gestures.forEach((gesture) => gesture.dispose()),
    [gestures]
  );
  return gestures;
}

/**
 * Fires the moment a finger lands, where a tap waits for it to lift: a long
 * press that begins immediately.
 */
export function usePress(onPress: () => void) {
  const latest = useLatest(onPress);
  const gestures = useMemo(() => {
    const gesture = new LongPressGestureRecognizer();
    gesture.minimumPressDuration = 0;
    gesture.onLongPress = (recognizer) => {
      if (recognizer.state === GestureRecognizerState.Began) {
        latest.current();
      }
    };
    return [gesture];
  }, [latest]);
  useEffect(
    () => () => gestures.forEach((gesture) => gesture.dispose()),
    [gestures]
  );
  return gestures;
}

/**
 * Holding a view for a moment, and letting go. A gesture that is taken away
 * counts as letting go.
 */
export function useHold(onHold: () => void, onRelease: () => void) {
  const latest = useLatest({ onHold, onRelease });
  const gestures = useMemo(() => {
    const gesture = new LongPressGestureRecognizer();
    gesture.minimumPressDuration = 0.35;
    // A hand that holds a phone and sings is not still.
    gesture.allowableMovement = 40;
    gesture.onLongPress = ({ state }) => {
      if (state === GestureRecognizerState.Began) {
        latest.current.onHold();
      } else if (
        state === GestureRecognizerState.Ended ||
        state === GestureRecognizerState.Cancelled
      ) {
        latest.current.onRelease();
      }
    };
    return [gesture];
  }, [latest]);
  useEffect(
    () => () => gestures.forEach((gesture) => gesture.dispose()),
    [gestures]
  );
  return gestures;
}
