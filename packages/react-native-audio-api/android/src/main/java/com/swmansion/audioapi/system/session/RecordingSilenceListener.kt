package com.swmansion.audioapi.system.session

import android.media.AudioManager
import android.media.AudioRecordingConfiguration
import android.os.Build
import android.os.Handler
import androidx.annotation.RequiresApi
import com.swmansion.audioapi.system.AudioEvent
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.NativeRecorderControl
import com.swmansion.audioapi.system.SystemSubscription
import java.util.concurrent.Executor

/**
 * Emits `interruption` when the system silences the active recorder's capture (a call, the
 * Assistant, another recorder, the mic privacy toggle) and when it lets go, without requesting
 * audio focus. Requires API 29; a no-op below. [register] and [unregister] run on the main thread,
 * which is where the state is written.
 *
 * The recorder's configuration is the one whose client audio session id matches the open capture
 * stream, read on every callback because a disconnect reopens the stream with a new id. A callback
 * without that configuration leaves the state as it was: missing is unknown, not unsilenced.
 *
 * `ended` is held while the audio mode is a call mode other than the one at `began`, so a recording
 * is not resumed mid-call. A system call silences capture while still ringing, so its call mode
 * starts after `began`; a communication mode the host app had already set does not hold `ended`.
 */
class RecordingSilenceListener(
  private val audioManager: AudioManager,
  private val emitter: AudioEventEmitter,
  private val mainHandler: Handler,
) : SystemSubscription {
  private var recordingCallback: AudioManager.AudioRecordingCallback? = null

  @Volatile
  private var isCaptureSilenced = false

  /** The audio mode when `began` was emitted; null while no interruption is in progress. */
  @Volatile
  private var modeAtBegan: Int? = null

  private var isAwaitingCallEnd = false

  // AudioManager.OnModeChangedListener is API 31+; held untyped so API 29–30 never resolve it.
  private var modeChangedListener: Any? = null
  private val modePoll =
    object : Runnable {
      override fun run() {
        emitEndedUnlessHeld()
        if (isAwaitingCallEnd) {
          mainHandler.postDelayed(this, MODE_POLL_INTERVAL_MS)
        }
      }
    }

  override fun register() {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q || recordingCallback != null) {
      return
    }
    val callback =
      object : AudioManager.AudioRecordingCallback() {
        override fun onRecordingConfigChanged(configs: MutableList<AudioRecordingConfiguration>) {
          onRecordingConfigurations(configs)
        }
      }
    recordingCallback = callback
    audioManager.registerAudioRecordingCallback(callback, mainHandler)
    onRecordingConfigurations(audioManager.activeRecordingConfigurations)
  }

  /** Stops observing without emitting. */
  override fun unregister() {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
      return
    }
    recordingCallback?.let { audioManager.unregisterAudioRecordingCallback(it) }
    recordingCallback = null
    reset()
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
    return (config?.isClientSilenced ?: isCaptureSilenced) || isEndedHeld()
  }

  @RequiresApi(Build.VERSION_CODES.Q)
  private fun onRecordingConfigurations(configs: List<AudioRecordingConfiguration>) {
    val sessionId = NativeRecorderControl.captureSessionId()
    if (sessionId == 0) {
      reset()
      return
    }
    val config = configs.firstOrNull { it.clientAudioSessionId == sessionId } ?: return

    isCaptureSilenced = config.isClientSilenced
    if (!isCaptureSilenced) {
      emitEndedUnlessHeld()
      return
    }
    stopAwaitingCallEnd()
    if (modeAtBegan == null) {
      modeAtBegan = audioManager.mode
      emit("began", shouldResume = false)
    }
  }

  private fun emitEndedUnlessHeld() {
    if (modeAtBegan == null || isCaptureSilenced) {
      stopAwaitingCallEnd()
      return
    }
    if (isEndedHeld()) {
      startAwaitingCallEnd()
      return
    }
    stopAwaitingCallEnd()
    modeAtBegan = null
    emit("ended", shouldResume = true)
  }

  private fun isEndedHeld(): Boolean {
    val began = modeAtBegan ?: return false
    val mode = audioManager.mode
    return isCallMode(mode) && mode != began
  }

  private fun isCallMode(mode: Int): Boolean =
    mode == AudioManager.MODE_IN_CALL ||
      mode == AudioManager.MODE_IN_COMMUNICATION ||
      (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && mode == AudioManager.MODE_CALL_SCREENING)

  private fun startAwaitingCallEnd() {
    if (isAwaitingCallEnd) {
      return
    }
    isAwaitingCallEnd = true
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      addModeChangedListener()
      // The mode may have changed between the last read and the registration.
      mainHandler.post { emitEndedUnlessHeld() }
    } else {
      mainHandler.postDelayed(modePoll, MODE_POLL_INTERVAL_MS)
    }
  }

  private fun stopAwaitingCallEnd() {
    if (!isAwaitingCallEnd) {
      return
    }
    isAwaitingCallEnd = false
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      removeModeChangedListener()
    } else {
      mainHandler.removeCallbacks(modePoll)
    }
  }

  @RequiresApi(Build.VERSION_CODES.S)
  private fun addModeChangedListener() {
    val listener = AudioManager.OnModeChangedListener { emitEndedUnlessHeld() }
    modeChangedListener = listener
    audioManager.addOnModeChangedListener(Executor { mainHandler.post(it) }, listener)
  }

  @RequiresApi(Build.VERSION_CODES.S)
  private fun removeModeChangedListener() {
    (modeChangedListener as? AudioManager.OnModeChangedListener)?.let {
      audioManager.removeOnModeChangedListener(it)
    }
    modeChangedListener = null
  }

  private fun reset() {
    stopAwaitingCallEnd()
    modeAtBegan = null
    isCaptureSilenced = false
  }

  private fun emit(
    type: String,
    shouldResume: Boolean,
  ) = emitter.emit(AudioEvent.INTERRUPTION, mapOf("type" to type, "shouldResume" to shouldResume))

  private companion object {
    private const val MODE_POLL_INTERVAL_MS = 1_000L
  }
}
