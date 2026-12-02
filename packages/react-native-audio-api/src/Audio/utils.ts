import {
  useCallback,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from 'react';
import { Image, Platform } from 'react-native';
import AudioContext from '../core/AudioContext';
import type BaseAudioContext from '../core/BaseAudioContext';
import {
  AudioProps,
  AudioPropsBase,
  AudioSource,
  AudioTagPlaybackState,
} from './types';

export function isPlaybackActive(state: AudioTagPlaybackState): boolean {
  return state === 'playing' || state === 'buffering';
}

const noop = () => {};
const noopError = (_error: Error) => {};
const noopNumber = (_number: number) => {};

/**
 * Merge props with defaults. `resolvedContext` must be stable when using the
 * implicit default (see `useStableAudioProps` — one `AudioContext` per hook
 * mount).
 */
export function withPropsDefaults(
  props: AudioProps,
  resolvedContext: BaseAudioContext | undefined
): AudioPropsBase {
  return {
    ...props,
    autoPlay: props.autoPlay ?? false,
    controls: props.controls ?? false,
    loop: props.loop ?? false,
    muted: props.muted ?? false,
    preload: props.preload || 'auto',
    forceDownload: props.forceDownload ?? false,
    source: props.source ?? '',
    playbackRate: props.playbackRate ?? 1.0,
    preservesPitch: props.preservesPitch ?? true,
    volume: props.volume ?? 1.0,
    context: resolvedContext,
    onLoadStart: props.onLoadStart ?? noop,
    onLoad: props.onLoad ?? noop,
    onError: props.onError ?? noopError,
    onPositionChange: props.onPositionChange ?? noopNumber,
    onEnded: props.onEnded ?? noop,
    onPlay: props.onPlay ?? noop,
    onPause: props.onPause ?? noop,
    onVolumeChange: props.onVolumeChange ?? noopNumber,
    onWaiting: props.onWaiting ?? noop,
    onPlaying: props.onPlaying ?? noop,
  };
}

/**
 * Returns `providedContext`, or an `AudioContext` created for this component
 * when there is none. A context created here is closed once the component no
 * longer uses it. Web plays through the `<audio>` element and gets no context.
 */
function useProvidedOrOwnedContext(
  providedContext: BaseAudioContext | undefined
): BaseAudioContext | undefined {
  const ownedContext = useMemo(
    () =>
      Platform.OS === 'web' || providedContext ? undefined : new AudioContext(),
    [providedContext]
  );
  const ownedContextInUseRef = useRef<AudioContext | undefined>(undefined);

  useEffect(() => {
    if (!ownedContext) {
      return;
    }

    ownedContextInUseRef.current = ownedContext;

    return () => {
      ownedContextInUseRef.current = undefined;
      // Deferred because React's Strict Mode runs this cleanup and then the
      // effect again for a component that stays mounted, which must keep its
      // context open.
      setTimeout(() => {
        if (ownedContextInUseRef.current !== ownedContext) {
          ownedContext.close().catch(() => {});
        }
      }, 0);
    };
  }, [ownedContext]);

  return providedContext ?? ownedContext;
}

/**
 * Returns a function whose identity never changes and which calls the
 * `callback` of the latest render. Lets effects and memoized callbacks use a
 * handler prop without re-running each time the parent passes a new inline
 * function.
 */
function useLatestCallback<Args extends unknown[]>(
  callback: ((...args: Args) => void) | undefined
): (...args: Args) => void {
  const latestCallbackRef = useRef(callback);

  // A layout effect, so the ref is current before any passive effect of the
  // same commit can call the handler.
  useLayoutEffect(() => {
    latestCallbackRef.current = callback;
  }, [callback]);

  return useCallback(
    (...args: Args) => latestCallbackRef.current?.(...args),
    []
  );
}

/**
 * Fills in the prop defaults and makes every event handler identity-stable, so
 * the component can list handlers as dependencies without reacting to a parent
 * that re-creates them on each render.
 */
export function useStableAudioProps(props: AudioProps): AudioPropsBase {
  const resolvedContext = useProvidedOrOwnedContext(props.context);

  return {
    ...withPropsDefaults(props, resolvedContext),
    onLoadStart: useLatestCallback(props.onLoadStart),
    onLoad: useLatestCallback(props.onLoad),
    onError: useLatestCallback(props.onError),
    onPositionChange: useLatestCallback(props.onPositionChange),
    onEnded: useLatestCallback(props.onEnded),
    onPlay: useLatestCallback(props.onPlay),
    onPause: useLatestCallback(props.onPause),
    onVolumeChange: useLatestCallback(props.onVolumeChange),
    onWaiting: useLatestCallback(props.onWaiting),
    onPlaying: useLatestCallback(props.onPlaying),
  };
}

/**
 * A value that follows `propValue` until the returned setter overrides it, and
 * follows the prop again as soon as the prop changes: whichever of the two was
 * written last wins, as with the attributes and properties of a web `<audio>`.
 */
export function usePropWithOverride<T>(
  propValue: T
): [value: T, override: (value: T) => void] {
  const [overriddenProp, setOverriddenProp] = useState(propValue);
  const [override, setOverride] = useState<{ value: T } | null>(null);

  // Adjusting state while rendering, instead of in an effect, keeps a render
  // with the stale override from ever reaching the audio node.
  if (!Object.is(overriddenProp, propValue)) {
    setOverriddenProp(propValue);
    setOverride(null);
  }

  const overrideValue = useCallback((value: T) => setOverride({ value }), []);
  const isOverrideCurrent = override && Object.is(overriddenProp, propValue);

  return [isOverrideCurrent ? override.value : propValue, overrideValue];
}

export function resolveSourcePath(source: AudioSource): string {
  if (typeof source === 'string') {
    return source;
  }

  if (typeof source === 'number') {
    const uri = Image.resolveAssetSource(source)?.uri;
    return uri ?? '';
  }

  return source.uri ?? '';
}

export function getSourceHeaders(
  source: AudioSource
): Record<string, string> | undefined {
  if (typeof source === 'object' && source && 'headers' in source) {
    return source.headers;
  }

  return undefined;
}
