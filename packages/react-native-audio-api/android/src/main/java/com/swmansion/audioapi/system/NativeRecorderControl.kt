package com.swmansion.audioapi.system

/**
 * Direct access to the active C++ recorder, independent of the JS runtime.
 * This is what allows the recording-notification stop action to end a recording
 * after the app task has been removed.
 *
 * The host loads the native library, whose name is its own; until then every call throws a
 * [LinkageError].
 */
object NativeRecorderControl {
  /**
   * The file info is stashed natively for
   * `AudioRecorder.consumeLastRecordingResult()` on the JS side.
   */
  fun stop(): RecorderState = RecorderState.fromOrdinal(stopActiveRecording())

  /** Pauses an actively recording session; a no-op in any other state. */
  fun pause(): RecorderState = RecorderState.fromOrdinal(pauseActiveRecording())

  /** Resumes a paused session; a no-op in any other state. */
  fun resume(): RecorderState = RecorderState.fromOrdinal(resumeActiveRecording())

  /** Non-blocking read of the recorder state; [RecorderState.IDLE] when there is none. */
  fun currentState(): RecorderState = RecorderState.fromOrdinal(currentRecorderState())

  /** Audio session id of the open capture stream; 0 when there is none. Non-blocking. */
  fun captureSessionId(): Int = activeCaptureSessionId()

  /**
   * While true, the capture callback drops its audio, so the recording skips the time the system silences it.
   *
   * @return whether the state changed.
   */
  fun setCaptureInterrupted(interrupted: Boolean): Boolean = publishCaptureInterrupted(interrupted)

  /** Whether a recording is running and the system silences it. Non-blocking. */
  fun isRecordingInterrupted(): Boolean = isActiveRecordingInterrupted()

  @JvmStatic
  private external fun stopActiveRecording(): Int

  @JvmStatic
  private external fun pauseActiveRecording(): Int

  @JvmStatic
  private external fun resumeActiveRecording(): Int

  @JvmStatic
  private external fun currentRecorderState(): Int

  @JvmStatic
  private external fun activeCaptureSessionId(): Int

  @JvmStatic
  private external fun isActiveRecordingInterrupted(): Boolean

  @JvmStatic
  private external fun publishCaptureInterrupted(interrupted: Boolean): Boolean
}
