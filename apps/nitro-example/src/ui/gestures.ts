import { useEffect, useLayoutEffect, useMemo, useRef } from 'react';
import {
  GestureRecognizerState,
  LongPressGestureRecognizer,
  PanGestureRecognizer,
  TapGestureRecognizer,
} from 'nitro-ui-renderer';
import type { ViewSpec } from 'nitro-ui-renderer';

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

interface Disposable {
  dispose(): void;
}

function useDisposedOnUnmount(gestures: Disposable[]) {
  useEffect(
    () => () => gestures.forEach((gesture) => gesture.dispose()),
    [gestures]
  );
}

/** A tap recognizer for a host view's `gestureRecognizers`, calling the latest `onTap`. */
export function useTap(onTap: () => void, isEnabled = true) {
  const latest = useLatest(onTap);
  const gestures = useMemo(() => {
    const gesture = new TapGestureRecognizer();
    gesture.onTap = () => latest.current();
    return [gesture];
  }, [latest]);
  useLayoutEffect(() => {
    gestures[0].isEnabled = isEnabled;
  }, [gestures, isEnabled]);
  useDisposedOnUnmount(gestures);
  return gestures;
}

export interface PressHandlers {
  /** The moment a finger lands. */
  onPressIn?: () => void;
  /** The finger lifted or the touch was cancelled. */
  onPressOut?: () => void;
}

/**
 * Follows a finger from touch-down to release, where a tap only reports the
 * release: a long press that begins immediately. It claims the touch, so don't
 * put it on rows of a scroll view.
 */
export function usePress(handlers: PressHandlers) {
  const latest = useLatest(handlers);
  const gestures = useMemo(() => {
    const gesture = new LongPressGestureRecognizer();
    gesture.minimumPressDuration = 0;
    gesture.onLongPress = (recognizer) => {
      const { state } = recognizer;
      if (state === GestureRecognizerState.Began) {
        latest.current.onPressIn?.();
      } else if (
        state === GestureRecognizerState.Ended ||
        state === GestureRecognizerState.Cancelled ||
        state === GestureRecognizerState.Failed
      ) {
        latest.current.onPressOut?.();
      }
    };
    return [gesture];
  }, [latest]);
  useDisposedOnUnmount(gestures);
  return gestures;
}

/** A drag, in points, relative to where it began. */
export interface PanEvent {
  translationX: number;
  translationY: number;
  velocityX: number;
  velocityY: number;
  /** The view the recognizer is attached to. */
  view: ViewSpec;
}

export interface PanHandlers {
  onBegin?: (event: PanEvent) => void;
  onChange?: (event: PanEvent) => void;
  /** Also called when the system cancels the drag. */
  onEnd?: (event: PanEvent) => void;
}

/** A pan recognizer for a host view's `gestureRecognizers`, calling the latest handlers. */
export function usePan(handlers: PanHandlers, isEnabled = true) {
  const latest = useLatest(handlers);
  const gestures = useMemo(() => {
    const gesture = new PanGestureRecognizer();
    gesture.onPan = (recognizer, view) => {
      const translation = recognizer.translation(view);
      const velocity = recognizer.velocity(view);
      const event: PanEvent = {
        translationX: translation.x,
        translationY: translation.y,
        velocityX: velocity.x,
        velocityY: velocity.y,
        view,
      };
      const { state } = recognizer;
      if (state === GestureRecognizerState.Began) {
        latest.current.onBegin?.(event);
      } else if (state === GestureRecognizerState.Changed) {
        latest.current.onChange?.(event);
      } else if (
        state === GestureRecognizerState.Ended ||
        state === GestureRecognizerState.Cancelled
      ) {
        latest.current.onEnd?.(event);
      }
    };
    return [gesture];
  }, [latest]);
  useLayoutEffect(() => {
    gestures[0].isEnabled = isEnabled;
  }, [gestures, isEnabled]);
  useDisposedOnUnmount(gestures);
  return gestures;
}
