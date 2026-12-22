import { useCallback, useEffect, useLayoutEffect, useRef } from 'react';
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
const noopVolume = (_volume: number, _muted: boolean) => {};

/** Merge props with defaults. */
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
    context: resolvedContext,
    onLoadStart: props.onLoadStart ?? noop,
    onLoad: props.onLoad ?? noop,
    onError: props.onError ?? noopError,
    onPositionChange: props.onPositionChange ?? noopNumber,
    onEnded: props.onEnded ?? noop,
    onPlay: props.onPlay ?? noop,
    onPause: props.onPause ?? noop,
    onVolumeChange: props.onVolumeChange ?? noopVolume,
    onWaiting: props.onWaiting ?? noop,
    onPlaying: props.onPlaying ?? noop,
  };
}

/** The context of the tags given none, and how many mounted tags hold it. */
let shared: { context: AudioContext; holders: number } | undefined;

function getSharedContext(): AudioContext {
  shared ??= { context: new AudioContext(), holders: 0 };
  return shared.context;
}

/**
 * Returns `providedContext`, or the context shared by every tag given none. The
 * last mounted tag to let go of the shared context closes it, and the next tag
 * starts a new one. Web plays through the `<audio>` element and gets no
 * context.
 */
function useResolvedContext(
  providedContext: BaseAudioContext | undefined
): BaseAudioContext | undefined {
  const sharedContext =
    providedContext || Platform.OS === 'web' ? undefined : getSharedContext();

  useEffect(() => {
    const entry = shared;
    if (!sharedContext || entry?.context !== sharedContext) {
      return;
    }
    entry.holders += 1;

    return () => {
      entry.holders -= 1;
      // cleanup after sync code, it fixes a problem that in strict mode we would close the context
      // before the next useEffect run, resulting in closed context
      // microtask invoke after the next useEffect run, so we would have holders > 0 and no cleanup
      queueMicrotask(() => {
        if (entry.holders === 0 && shared === entry) {
          shared = undefined;
          entry.context.close().catch(() => {});
        }
      });
    };
  }, [sharedContext]);

  return providedContext ?? sharedContext;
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
  const resolvedContext = useResolvedContext(props.context);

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
