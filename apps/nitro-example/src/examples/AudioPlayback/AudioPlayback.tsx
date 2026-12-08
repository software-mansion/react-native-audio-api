import { useEffect, useState } from 'react';
import type { FC } from 'react';
import { Text, View } from 'nitro-ui-renderer';
import { AudioManager, PlaybackNotificationManager } from 'nitro-audio-api';

import {
  Container,
  ProgressBar,
  RoundButton,
  SegmentedControl,
  Slider,
  type SegmentedControlOption,
} from '../../components';
import { voiceSample as staticAsset } from '../../assets/audio';
import { colors, layout } from '../../styles';
import { activatePlaybackSession, useAudioContext } from '../../utils/audio';
import AudioPlayer from '../../utils/AudioPlayer';

type TimeStretching = 'pitchCorrection' | 'linear';

const timeStretchingOptions: SegmentedControlOption<TimeStretching>[] = [
  { value: 'pitchCorrection', label: 'Keep pitch' },
  { value: 'linear', label: 'Linear' },
];

const playbackSpeed = { min: 0.5, max: 2, step: 0.25 } as const;

async function showPlaybackNotification(duration: number) {
  await AudioManager.requestNotificationPermissions();
  await PlaybackNotificationManager.show({
    title: 'Audio Playback',
    artist: 'Software Mansion',
    artwork: 'https://wallpaperaccess.com/full/2658793.jpg',
    album: 'Audio API',
    androidSmallIcon: 'logo',
    duration,
    state: 'paused',
    speed: 1.0,
    elapsedTime: 0,
    skipInterval: 10, // seconds to skip on fast-forward/rewind; default: 15
  });
  await PlaybackNotificationManager.enableControl('skipBackward', true);
  await PlaybackNotificationManager.enableControl('nextTrack', true);
  await PlaybackNotificationManager.enableControl('skipForward', true);
  await PlaybackNotificationManager.enableControl('previousTrack', true);
  await PlaybackNotificationManager.enableControl('pause', true);
  await PlaybackNotificationManager.enableControl('play', true);
  await PlaybackNotificationManager.enableControl('seekTo', true);
}

const AudioPlayback: FC = () => {
  const [isPlaying, setIsPlaying] = useState(false);
  const [isLoading, setIsLoading] = useState(true);
  const [progress, setProgress] = useState(0);
  const [wasPlaying, setWasPlaying] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [speed, setSpeed] = useState(1);
  const [timeStretching, setTimeStretching] =
    useState<TimeStretching>('pitchCorrection');

  const audioContext = useAudioContext();
  const [player] = useState(
    () =>
      new AudioPlayer(audioContext, {
        onPositionChanged: setProgress,
        onEnded: () => setIsPlaying(false),
      })
  );

  const togglePlayPause = async () => {
    if (isPlaying) {
      await player.pause();
      setIsPlaying(false);
      return;
    }

    setError(null);
    try {
      await activatePlaybackSession();
    } catch (sessionError) {
      console.error('Failed to activate audio session:', sessionError);
      setError('Failed to activate audio session for playback.');
      return;
    }

    await player.play();
    setIsPlaying(true);
  };

  const onSpeedChange = (newSpeed: number) => {
    setSpeed(newSpeed);
    player.setPlaybackRate(newSpeed);
  };

  const onTimeStretchingChange = (algorithm: TimeStretching) => {
    setTimeStretching(algorithm);
    player.setPitchCorrection(algorithm === 'pitchCorrection');
  };

  useEffect(() => {
    let isCancelled = false;

    (async () => {
      await player.load(staticAsset);
      if (isCancelled) {
        return;
      }
      setIsLoading(false);

      await showPlaybackNotification(player.getDuration());
      // Left the screen while the notification was being set up.
      if (isCancelled) {
        PlaybackNotificationManager.hide();
      }
    })().catch((error) => console.error('Failed to set up playback:', error));

    return () => {
      isCancelled = true;
      player.dispose();
      PlaybackNotificationManager.hide();
      AudioManager.setAudioSessionActivity(false);
    };
  }, [player]);

  useEffect(() => {
    AudioManager.observeAudioInterruptions(true);

    const playListener = PlaybackNotificationManager.addEventListener(
      'playbackNotificationPlay',
      () => {
        player.play();
        setIsPlaying(true);
      }
    );

    const pauseListener = PlaybackNotificationManager.addEventListener(
      'playbackNotificationPause',
      () => {
        player.pause();
        setIsPlaying(false);
      }
    );

    const skipForwardListener = PlaybackNotificationManager.addEventListener(
      'playbackNotificationSkipForward',
      (event) => player.seekBy(event.value)
    );

    const skipBackwardListener = PlaybackNotificationManager.addEventListener(
      'playbackNotificationSkipBackward',
      (event) => player.seekBy(-event.value)
    );

    const nextTrackListener = PlaybackNotificationManager.addEventListener(
      'playbackNotificationNextTrack',
      () => console.log('Next track event received from notification')
    );

    const previousTrackListener = PlaybackNotificationManager.addEventListener(
      'playbackNotificationPreviousTrack',
      () => console.log('Previous track event received from notification')
    );

    const seekToListener = PlaybackNotificationManager.addEventListener(
      'playbackNotificationSeekTo',
      (event) => player.seekBy(event.value - player.getElapsedTime())
    );

    const interruptionSubscription = AudioManager.addSystemEventListener(
      'interruption',
      async (event) => {
        if (event.type === 'began' && isPlaying) {
          await player.pause();
          setIsPlaying(false);
          setWasPlaying(true);
          return;
        }

        if (event.type === 'ended' && wasPlaying) {
          setTimeout(async () => {
            player.setVolume(1.0);
            AudioManager.setAudioSessionActivity(true);
            await player.play();
            setIsPlaying(true);
            setWasPlaying(false);
          }, 500);
        }
      }
    );

    const duckListener = AudioManager.addSystemEventListener('duck', () => {
      player.setVolume(0.2);
    });

    return () => {
      playListener.remove();
      pauseListener.remove();
      skipForwardListener.remove();
      skipBackwardListener.remove();
      seekToListener.remove();
      interruptionSubscription?.remove();
      duckListener.remove();
      nextTrackListener.remove();
      previousTrackListener.remove();
    };
  }, [player, isPlaying, wasPlaying]);

  return (
    <Container centered layout={{ gap: layout.screenPadding * 2 }}>
      <RoundButton
        icon={isPlaying ? 'pause' : 'play'}
        onPress={togglePlayPause}
        loading={isLoading}
        disabled={isLoading}
      />
      {error && (
        <Text color={colors.danger} fontSize={13} textAlign="center">
          {error}
        </Text>
      )}
      <ProgressBar progress={progress} />
      <View layout={{ alignSelf: 'stretch', gap: layout.screenPadding }}>
        <Slider
          label="Playback speed"
          min={playbackSpeed.min}
          max={playbackSpeed.max}
          step={playbackSpeed.step}
          value={speed}
          onValueChange={onSpeedChange}
        />
        <SegmentedControl
          options={timeStretchingOptions}
          value={timeStretching}
          onChange={onTimeStretchingChange}
        />
      </View>
    </Container>
  );
};

export default AudioPlayback;
