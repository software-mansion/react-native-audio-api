import {
  AudioBuffer,
  AudioContext,
  AudioManager,
} from 'react-native-audio-api';
import type { AudioContextOptions, IOSMode } from 'react-native-audio-api';

import { sleep } from '../sleep';
import {
  activatePlaybackSession,
  activateRecordingSession,
} from './audioSessions';
import {
  LONG_PLAYBACK_SECONDS,
  MIN_DECODED_DURATION_SECONDS,
  PLAYBACK_PROGRESS_TIMEOUT_MS,
  PLAYBACK_STALL_WINDOW_MS,
  POSITION_POLL_INTERVAL_MS,
  PROGRESS_STEP_SECONDS,
  RECORDING_CALLBACK_TIMEOUT_MS,
  RECORDING_STALL_WINDOW_MS,
  SHORT_PLAYBACK_MS,
  SHORT_RECORDING_MS,
  TONE_SECONDS,
} from './constants';
import {
  formatPlaybackProgressStats,
  getPlaybackProgressThreshold,
  waitForCondition,
} from './helpers';
import StopRequestedError from './StopRequestedError';
import type StressResourceOwner from './StressResourceOwner';
import type { PlaybackProgressStats, RecordingCapture } from './types';

/** The building blocks the scenarios share, and the state of one suite run. */
export default class StressHarness {
  public readonly resources: StressResourceOwner;

  private log: (message: string) => void = () => {};
  private stopRequested = false;
  private knownIssues: string[] = [];

  constructor(resources: StressResourceOwner) {
    this.resources = resources;
  }

  beginRun(log: (message: string) => void): void {
    this.log = log;
    this.stopRequested = false;
    this.knownIssues = [];
  }

  requestStop(): void {
    this.stopRequested = true;
  }

  ensureCanContinue(): void {
    if (this.stopRequested) {
      throw new StopRequestedError();
    }
  }

  /** The known issues noted since the last call. */
  takeKnownIssues(): string[] {
    const issues = this.knownIssues;
    this.knownIssues = [];
    return issues;
  }

  async hardReset(reason: string): Promise<void> {
    this.log(`Hard reset: ${reason}`);
    await this.resources.recreate();
  }

  async waitForPlaybackProgress(
    minimumSeconds: number,
    contextLabel: string
  ): Promise<PlaybackProgressStats> {
    const { context, playback } = this.resources.getReadyResources();
    const startedAt = Date.now();
    const positionSamples: number[] = [];
    const engineSamples: number[] = [];
    const engineStartTimeSeconds = context.currentTime;
    let maxObserved = 0;
    let lastSnapshot = playback.snapshot();
    let lastEngineTimeSeconds = engineStartTimeSeconds;

    const collectStats = (): PlaybackProgressStats => ({
      engineEndTimeSeconds: lastEngineTimeSeconds,
      engineDeltaSeconds: lastEngineTimeSeconds - engineStartTimeSeconds,
      engineSamples,
      engineStartTimeSeconds,
      positionMaxObservedSeconds: maxObserved,
      positionSamples,
      thresholdSeconds: minimumSeconds,
    });

    while (Date.now() - startedAt < PLAYBACK_PROGRESS_TIMEOUT_MS) {
      this.ensureCanContinue();
      lastSnapshot = playback.snapshot();
      lastEngineTimeSeconds = context.currentTime;
      positionSamples.push(lastSnapshot.lastPositionSeconds);
      engineSamples.push(lastEngineTimeSeconds);
      maxObserved = Math.max(maxObserved, lastSnapshot.lastPositionSeconds);

      if (lastSnapshot.lastPositionSeconds >= minimumSeconds) {
        return collectStats();
      }

      await sleep(POSITION_POLL_INTERVAL_MS);
    }

    // RNAA-586: once the library's event queue runs out of blocks, audio-thread events such as
    // onpositionchanged are dropped for the rest of the process while playback still renders.
    // A running clock with no position event at all is that, not a stalled node.
    const stats = collectStats();
    if (stats.engineDeltaSeconds >= minimumSeconds && maxObserved === 0) {
      this.knownIssues.push(
        `${contextLabel}: ${formatPlaybackProgressStats(stats)}`
      );
      this.log(
        `${contextLabel}: no position events while the clock ran; treated as known issue RNAA-586`
      );
      return stats;
    }

    const { recorder, callbackCount, lastRecorderError } = this.resources;
    throw new Error(
      [
        `${contextLabel}: playback progress check failed`,
        formatPlaybackProgressStats(collectStats()),
        `contextState=${context.state}`,
        `playbackActive=${lastSnapshot.isActive}`,
        `playbackEnded=${lastSnapshot.ended}`,
        `recorderRecording=${recorder?.isRecording() ?? false}`,
        `recorderPaused=${recorder?.isPaused() ?? false}`,
        `recorderCallbacks=${callbackCount}`,
        `lastRecorderError=${lastRecorderError ?? 'none'}`,
      ].join(', ')
    );
  }

  /** Waits until the running playback moves on from where it is now. */
  async waitForMorePlayback(contextLabel: string): Promise<void> {
    const { playback } = this.resources.getReadyResources();
    await this.waitForPlaybackProgress(
      playback.snapshot().lastPositionSeconds + PROGRESS_STEP_SECONDS,
      contextLabel
    );
  }

  async waitForClock(
    context: AudioContext,
    contextLabel: string
  ): Promise<void> {
    const startSeconds = context.currentTime;
    await waitForCondition(
      () => context.currentTime - startSeconds >= PROGRESS_STEP_SECONDS,
      PLAYBACK_PROGRESS_TIMEOUT_MS,
      () =>
        `${contextLabel}: the context clock did not advance (state=${context.state})`
    );
  }

  async waitForPlaybackToStall(): Promise<void> {
    const { context, playback } = this.resources.getReadyResources();

    const engineStartTimeSeconds = context.currentTime;
    const before = playback.snapshot().lastPositionSeconds;
    await sleep(PLAYBACK_STALL_WINDOW_MS);
    const after = playback.snapshot().lastPositionSeconds;
    const engineDeltaSeconds = context.currentTime - engineStartTimeSeconds;

    if (after - before > 0.1) {
      throw new Error(
        `Playback still advanced after deactivation (${before.toFixed(2)}s -> ${after.toFixed(2)}s), engineDelta=${engineDeltaSeconds.toFixed(3)}s`
      );
    }
  }

  async waitForMoreRecordingCallbacks(count: number): Promise<void> {
    const target = this.resources.callbackCount + count;
    await waitForCondition(
      () => this.resources.callbackCount >= target,
      RECORDING_CALLBACK_TIMEOUT_MS,
      `Recorder did not emit ${count} more callback buffer(s)`
    );
  }

  async waitForRecordingToStall(): Promise<void> {
    const beforeCount = this.resources.callbackCount;
    await sleep(RECORDING_STALL_WINDOW_MS);
    const afterCount = this.resources.callbackCount;
    const recorder = this.resources.recorder;

    if (afterCount > beforeCount) {
      throw new Error(
        `Recorder callback count kept growing after deactivation (${beforeCount} -> ${afterCount})`
      );
    }

    if (recorder && recorder.isRecording() && !recorder.isPaused()) {
      throw new Error(
        'Recorder still reports an active recording after deactivation'
      );
    }
  }

  async performCleanRecording(iosMode?: IOSMode): Promise<RecordingCapture> {
    await activateRecordingSession(iosMode);

    this.resources.configureRecorderTap();
    await this.resources.startRecording();
    await this.waitForMoreRecordingCallbacks(1);
    await sleep(SHORT_RECORDING_MS);

    const capture = await this.resources.stopRecordingAndDecode();

    if (capture.fileDurationSeconds < MIN_DECODED_DURATION_SECONDS) {
      throw new Error(
        `Recorded file duration is too short: ${capture.fileDurationSeconds.toFixed(3)}s`
      );
    }

    await AudioManager.setAudioSessionActivity(false);
    return capture;
  }

  async performCleanPlayback(
    buffer: AudioBuffer,
    durationSeconds: number,
    contextLabel: string
  ): Promise<PlaybackProgressStats> {
    const { playback } = this.resources.getReadyResources();
    const progressThreshold = getPlaybackProgressThreshold(
      Math.min(buffer.duration, durationSeconds)
    );

    await activatePlaybackSession();
    await playback.play(buffer, durationSeconds);
    const playbackStats = await this.waitForPlaybackProgress(
      progressThreshold,
      contextLabel
    );
    await sleep(SHORT_PLAYBACK_MS);
    playback.stop();
    await AudioManager.setAudioSessionActivity(false);
    return playbackStats;
  }

  /**
   * Records while the bundled asset plays, and checks that pausing, resuming
   * and stopping the recorder never stops the playback. The caller owns the
   * session.
   */
  async performFullDuplex(contextLabel: string): Promise<RecordingCapture> {
    const { assetBuffer, playback, recorder } =
      this.resources.getReadyResources();

    this.resources.configureRecorderTap();
    await playback.play(assetBuffer, LONG_PLAYBACK_SECONDS);
    await this.waitForMorePlayback(`${contextLabel}: before recording`);

    await this.resources.startRecording();
    await this.waitForMoreRecordingCallbacks(2);
    await this.waitForMorePlayback(`${contextLabel}: while recording`);

    await recorder.pause();
    await this.waitForMorePlayback(`${contextLabel}: recorder paused`);

    await recorder.resume();
    await this.waitForMoreRecordingCallbacks(2);

    const capture = await this.resources.stopRecordingAndDecode();
    await this.waitForMorePlayback(`${contextLabel}: recorder stopped`);
    playback.stop();
    return capture;
  }

  /**
   * Plays a short tone in a context of its own, and checks that its clock runs,
   * `onended` arrives and it closes.
   */
  async playToneInNewContext(
    contextLabel: string,
    options?: AudioContextOptions
  ): Promise<void> {
    this.ensureCanContinue();
    const context = new AudioContext(options);
    try {
      await context.resume();

      const gain = context.createGain();
      gain.gain.value = 0.1;
      gain.connect(context.destination);

      let hasEnded = false;
      const tone = context.createOscillator();
      tone.onended = () => {
        hasEnded = true;
      };
      tone.connect(gain);
      tone.start();
      tone.stop(context.currentTime + TONE_SECONDS);

      await this.waitForClock(context, contextLabel);
      await waitForCondition(
        () => hasEnded,
        PLAYBACK_PROGRESS_TIMEOUT_MS,
        `${contextLabel}: onended never fired`
      );
      tone.disconnect();
      gain.disconnect();
    } finally {
      await context.close();
    }
  }
}
