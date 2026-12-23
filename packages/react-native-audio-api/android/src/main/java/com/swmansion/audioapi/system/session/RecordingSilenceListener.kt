package com.swmansion.audioapi.system.session

import android.media.AudioManager
import android.media.AudioRecordingConfiguration
import android.os.Build
import android.os.Handler
import androidx.annotation.RequiresApi
import com.swmansion.audioapi.system.AudioEvent
import com.swmansion.audioapi.system.AudioEventDispatcher
import com.swmansion.audioapi.system.NativeRecorderControl
import com.swmansion.audioapi.system.RecorderState
import com.swmansion.audioapi.system.SystemSubscription

/**
 * Tracks whether the system silences the active recorder's capture (a call, the Assistant, another
 * recorder, the mic privacy toggle), without requesting audio focus. Requires API 29; a no-op below.
 * Registered for the module's lifetime, so the capture callback drops silenced audio whether or not
 * JS observes; [isEmitting] only decides whether the `interruption` event is sent. The state lives in
 * `NativeRecorderControl`, which carries it over a reopened stream.
 *
 * The recorder's configuration is the one whose client audio session id matches the open capture
 * stream, read on every callback because a disconnect reopens the stream with a new id. A callback
 * without that configuration leaves the state as it was: missing is unknown, not unsilenced. Except
 * when nothing records: a paused or stopped stream is not listed, so the system would never report
 * the end of its interruption. That drops it without `ended`, which is only for a recorder that gets
 * the microphone back; a resume or a new recording that is still silenced begins a new one. The same
 * goes for a stream without an id, which can never be matched.
 */
class RecordingSilenceListener(
  private val audioManager: AudioManager,
  private val eventDispatcher: AudioEventDispatcher,
  private val mainHandler: Handler,
) : SystemSubscription {
  private val recordingCallback =
    object : AudioManager.AudioRecordingCallback() {
      override fun onRecordingConfigChanged(configs: MutableList<AudioRecordingConfiguration>) {
        onRecordingConfigurations(audioManager.activeRecordingConfigurations)
      }
    }

  @Volatile
  private var isRegistered = false

  /** Main thread. Whether `began` and `ended` reach JS; see [setEmitting]. */
  private var isEmitting = false

  /**
   * Set by `AudioRecorder.observeRecordingInterruptions`. Emits `began` when turned on during an
   * interruption. Any thread; applied on the main one, so it cannot interleave with a system callback
   * and send `began` twice or not at all.
   */
  fun setEmitting(enabled: Boolean) {
    mainHandler.post {
      val isTurnedOn = enabled && !isEmitting
      isEmitting = enabled
      if (isTurnedOn && isRegistered && NativeRecorderControl.isRecordingInterrupted()) {
        emit("began", shouldResume = false)
      }
    }
  }

  override fun register() {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q || isRegistered) {
      return
    }
    isRegistered = true
    audioManager.registerAudioRecordingCallback(recordingCallback, mainHandler)
    mainHandler.post { onRecordingConfigurations(audioManager.activeRecordingConfigurations) }
  }

  /** Stops tracking without emitting. */
  override fun unregister() {
    if (!isRegistered) {
      return
    }
    isRegistered = false
    audioManager.unregisterAudioRecordingCallback(recordingCallback)
    NativeRecorderControl.setCaptureInterrupted(false)
  }

  @RequiresApi(Build.VERSION_CODES.Q)
  private fun onRecordingConfigurations(configs: List<AudioRecordingConfiguration>) {
    // A callback already queued when unregister() ran is still delivered.
    if (!isRegistered) {
      return
    }
    // The recorder can replace stream A with stream B between reading the id and publishing the state,
    // so A's state may land on B and drop its audio for a moment. Harmless: B's start queues another
    // callback on this same thread, which runs after this one and publishes B's own state.
    val sessionId = NativeRecorderControl.captureSessionId()
    val config = configs.firstOrNull { it.clientAudioSessionId == sessionId }
    if (config == null) {
      if (sessionId == 0 || NativeRecorderControl.currentState() != RecorderState.RECORDING) {
        NativeRecorderControl.setCaptureInterrupted(false)
      }
      return
    }
    val isSilenced = config.isClientSilenced
    // The native state, not a copy: it follows a reopened stream.
    val hasChanged = NativeRecorderControl.setCaptureInterrupted(isSilenced)
    if (!hasChanged || !isEmitting) {
      return
    }
    if (isSilenced) {
      emit("began", shouldResume = false)
    } else {
      emit("ended", shouldResume = true)
    }
  }

  private fun emit(
    type: String,
    shouldResume: Boolean,
  ) = eventDispatcher.broadcastEvent(
    AudioEvent.INTERRUPTION,
    mapOf("type" to type, "shouldResume" to shouldResume, "source" to "recording"),
  )
}
