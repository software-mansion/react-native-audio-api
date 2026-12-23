import React, {
  ReactNode,
  useEffect,
  useImperativeHandle,
  useLayoutEffect,
  useMemo,
  useState,
  useSyncExternalStore,
} from 'react';
import { StyleSheet, View } from 'react-native';

import type { AudioTagHandle } from '../../core/AudioTagHandle';
import type { AudioProps } from '../../Audio/types';
import {
  AudioComponentContext,
  AudioProgressContext,
} from '../../Audio/AudioTagContext';
import AudioTagController from '../../Audio/AudioTagController';
import AudioElement from './AudioElement';

type AudioProgressProviderProps = {
  controller: AudioTagController;
  children: ReactNode;
};

/**
 * Subscribes to the playback position here, in a component of its own, so that
 * a position update re-renders this provider and not the whole tag.
 */
function AudioProgressProvider({
  controller,
  children,
}: AudioProgressProviderProps) {
  const progress = useSyncExternalStore(
    controller.subscribe,
    controller.getProgress
  );

  return (
    <AudioProgressContext.Provider value={progress}>
      {children}
    </AudioProgressContext.Provider>
  );
}

/**
 * React counterpart of the web `<audio>` element. Plays a local, bundled or
 * remote `source`, exposes the familiar `controls`, `autoPlay`, `loop`, `muted`
 * and `preload` props, and reports progress and lifecycle through `onLoad`,
 * `onPositionChange`, `onEnded` and friends. The `ref` is an `AudioTagHandle`
 * with `play`, `pause`, `seekToTime` and setters for volume, mute, playback
 * rate and pitch preservation, which are not props, as on the web.
 *
 * @see https://docs.swmansion.com/react-native-audio-api/docs/sources/audio-tag
 *
 * Remote http(s) sources are streamed over HTTP byte ranges, and HLS (.m3u8)
 * playlists play at all only when the native build includes FFmpeg. Without
 * it every remote file is downloaded in full before playback and an HLS
 * source rejects with `NotSupportedError`.
 * @see https://docs.swmansion.com/react-native-audio-api/docs/other/build-time-flags#enableffmpeg
 */
const Audio = React.memo(
  React.forwardRef<AudioTagHandle, AudioProps>((props, ref) => {
    const autoPlay = props.autoPlay ?? false;
    const loop = props.loop ?? false;
    const preload = props.preload || 'auto';
    const controls = props.controls ?? false;
    const { children } = props;

    const [controller] = useState(() => new AudioTagController(props));

    // After every commit, because a handler prop can change on its own; the
    // controller finds out what changed. A layout effect, so that a play()
    // from a parent's layout effect, or from a callback ref attached below,
    // already sees the new source.
    useLayoutEffect(() => {
      controller.update(props);
    });

    useImperativeHandle(ref, () => controller.handle, [controller]);

    // Passive, so that the ref is attached before a local source, which loads
    // synchronously, calls `onLoad`.
    useEffect(() => {
      controller.preload();
    });

    // Passive, unlike the update: a Suspense boundary that hides the tag runs
    // layout cleanups only, and playback goes on while it is hidden.
    useEffect(() => () => controller.unmount(), [controller]);

    const state = useSyncExternalStore(
      controller.subscribe,
      controller.getState
    );

    const ctxValue = useMemo(
      () => ({
        ...state,
        play: controller.handle.play,
        pause: controller.handle.pause,
        seekToTime: controller.handle.seekToTime,
        setVolume: controller.handle.setVolume,
        setMuted: controller.handle.setMuted,
        setPlaybackRate: controller.handle.setPlaybackRate,
        setPreservesPitch: controller.handle.setPreservesPitch,
        autoPlay,
        loop,
        preload,
      }),
      [controller, state, autoPlay, loop, preload]
    );

    // The same element for as long as its inputs are, so that a re-render of
    // the tag stops here: what is below updates through the contexts.
    const content = useMemo(
      () => (
        <AudioProgressProvider controller={controller}>
          <View style={styles.container}>
            <AudioElement controller={controller} controls={controls} />
            {children}
          </View>
        </AudioProgressProvider>
      ),
      [controller, controls, children]
    );

    return (
      <AudioComponentContext.Provider value={ctxValue}>
        {content}
      </AudioComponentContext.Provider>
    );
  })
);

const styles = StyleSheet.create({
  container: { alignSelf: 'stretch', width: '100%' },
});

export default Audio;
