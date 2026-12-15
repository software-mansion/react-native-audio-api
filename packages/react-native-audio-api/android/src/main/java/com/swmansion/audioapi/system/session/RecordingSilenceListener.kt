package com.swmansion.audioapi.system.session

import android.media.AudioManager
import android.media.AudioRecordingConfiguration
import android.os.Build
import android.os.Handler
import androidx.annotation.RequiresApi
import com.swmansion.audioapi.system.AudioEvent
import com.swmansion.audioapi.system.AudioEventEmitter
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
 * for a paused recorder: its stopped stream is not listed, so the system would never report the end
 * of the interruption. Pausing drops it without `ended`, which is only for a recorder that gets the
 * microphone back; a resume that is still silenced begins a new one.
 */
class RecordingSilenceListener(
  private val audioManager: AudioManager,
  private val emitter: AudioEventEmitter,
  private val mainHandler: Handler,
) : SystemSubscription {
  private val recordingCallback =
    object : AudioManager.AudioRecordingCallback() {
      override fun onRecordingConfigChanged(configs: MutableList<AudioRecordingConfiguration>) {
        onRecordingConfigurations(configs)
      }
    }
  private var isRegistered = false

  /** Whether `began` and `ended` reach JS, see `AudioSession.observeRecordingInterruptions`. Main thread. */
  var isEmitting = false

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

  /** Reads the recorder's configuration directly, so it does not need observation to be enabled. Any thread. */
  fun isRecordingSilenced(): Boolean {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
      return false
    }
    val sessionId = NativeRecorderControl.captureSessionId()
    if (sessionId == 0) {
      return false
    }
    val config = audioManager.activeRecordingConfigurations.firstOrNull { it.clientAudioSessionId == sessionId }
    return config?.isClientSilenced ?: NativeRecorderControl.isCaptureInterrupted()
  }

  @RequiresApi(Build.VERSION_CODES.Q)
  private fun onRecordingConfigurations(configs: List<AudioRecordingConfiguration>) {
    // A callback already queued when unregister() ran is still delivered.
    if (!isRegistered) {
      return
    }
    val sessionId = NativeRecorderControl.captureSessionId()
    if (sessionId == 0) {
      return
    }
    val config = configs.firstOrNull { it.clientAudioSessionId == sessionId }
    if (config == null) {
      if (NativeRecorderControl.currentState() == RecorderState.PAUSED) {
        NativeRecorderControl.setCaptureInterrupted(false)
      }
      return
    }
    val isSilenced = config.isClientSilenced
    // The native state, not a copy: it follows a reopened stream and starts clear for a new recording.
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
  ) = emitter.emit(
    AudioEvent.INTERRUPTION,
    mapOf("type" to type, "shouldResume" to shouldResume, "source" to "recording"),
  )
}
