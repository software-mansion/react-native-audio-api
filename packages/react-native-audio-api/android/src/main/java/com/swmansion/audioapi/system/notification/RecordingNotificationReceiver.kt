package com.swmansion.audioapi.system.notification

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.util.Log
import com.swmansion.audioapi.system.AudioEvent
import com.swmansion.audioapi.system.AudioEventDispatcher
import com.swmansion.audioapi.system.AudioSystem
import com.swmansion.audioapi.system.LogTag
import com.swmansion.audioapi.system.NativeRecorderControl
import com.swmansion.audioapi.system.RecorderState
import java.util.concurrent.Executors

class RecordingNotificationReceiver(
  private val eventDispatcher: AudioEventDispatcher,
  /**
   * Whether the pause and resume actions act on the recorder, or only notify JS and leave it to the
   * app. Null while no recording notification is shown: the receiver outlives the notification, so
   * a tap delivered after it was hidden is dropped.
   */
  private val nativePauseControl: () -> Boolean?,
) : BroadcastReceiver() {
  companion object {
    const val ACTION_PAUSE = "com.swmansion.audioapi.RECORDING_NOTIFICATION_PAUSE"
    const val ACTION_RESUME = "com.swmansion.audioapi.RECORDING_NOTIFICATION_RESUME"
    const val ACTION_STOP = "com.swmansion.audioapi.RECORDING_NOTIFICATION_STOP"
    const val ACTION_DISMISSED = "com.swmansion.audioapi.RECORDING_NOTIFICATION_DISMISSED"

    /** Boolean extra of [ACTION_DISMISSED]: whether the swipe ends the recording or the notification comes back. */
    const val EXTRA_DISMISS_STOPS_RECORDING = "com.swmansion.audioapi.DISMISS_STOPS_RECORDING"

    private const val TAG = LogTag.PREFIX + "RecordingNotificationReceiver"

    private val controlExecutor = Executors.newSingleThreadExecutor()
  }

  override fun onReceive(
    context: Context?,
    intent: Intent?,
  ) {
    if (intent == null) {
      return
    }
    val nativePauseControl = nativePauseControl() ?: return
    when (intent.action) {
      ACTION_PAUSE ->
        pauseOrResume(nativePauseControl, NativeRecorderControl::pause, RecorderState.PAUSED, AudioEvent.RECORDING_NOTIFICATION_PAUSE)
      ACTION_RESUME ->
        pauseOrResume(nativePauseControl, NativeRecorderControl::resume, RecorderState.RECORDING, AudioEvent.RECORDING_NOTIFICATION_RESUME)
      ACTION_STOP -> stopRecording()

      ACTION_DISMISSED -> {
        if (intent.getBooleanExtra(EXTRA_DISMISS_STOPS_RECORDING, false)) {
          stopRecording()
        } else {
          restoreWhileRecording()
        }
      }
    }
  }

  /** With native pause control off, the app pauses and resumes the recorder itself; JS only hears of the tap. */
  private fun pauseOrResume(
    nativePauseControl: Boolean,
    action: () -> RecorderState,
    intendedState: RecorderState,
    event: AudioEvent,
  ) = if (nativePauseControl) applyToRecorder(action, intendedState, event) else dispatchEventToJs(event)

  private fun stopRecording() =
    applyToRecorder(
      action = NativeRecorderControl::stop,
      intendedState = RecorderState.IDLE,
      event = AudioEvent.RECORDING_NOTIFICATION_STOP,
    )

  /**
   * Handles a swipe of a pinned notification. Since Android 14 the system lets the user
   * swipe away an ongoing notification even when it belongs to a foreground service, and
   * `setOngoing(true)` no longer prevents that. It can be set to rearming, even though
   * the user cancels it, it shows again
   */
  private fun restoreWhileRecording() =
    runOnControlThread("restore the dismissed recording notification") {
      NativeRecorderControl.currentState().takeIf { it != RecorderState.IDLE }?.let(::renderNotification)
    }

  /**
   * Unless native pause control is off, every action acts on the recorder natively so
   * the notification keeps working after the app task was removed, when no JS listener is
   * reachable.
   *
   * Runs on an executor because [onReceive] is called on the main thread and the native
   * calls take the recorder's locks
   */
  private fun applyToRecorder(
    action: () -> RecorderState,
    intendedState: RecorderState,
    event: AudioEvent,
  ) = runOnControlThread("handle ${event.name}") {
    val state = action()
    renderNotification(state)
    if (state == intendedState) {
      dispatchEventToJs(event)
    }
  }

  /** Keeps the broadcast alive until [block] finishes on [controlExecutor]; a failure is only logged. */
  private fun runOnControlThread(
    what: String,
    block: () -> Unit,
  ) {
    val pendingResult = goAsync()
    controlExecutor.execute {
      try {
        block()
      } catch (e: LinkageError) {
        Log.e(TAG, "Native library unavailable, cannot $what: ${e.message}", e)
      } catch (e: Exception) {
        Log.e(TAG, "Could not $what: ${e.message}", e)
      } finally {
        pendingResult.finish()
      }
    }
  }

  private fun renderNotification(state: RecorderState) {
    when (state) {
      RecorderState.RECORDING -> AudioSystem.notifications?.setRecordingPaused(false)
      RecorderState.PAUSED -> AudioSystem.notifications?.setRecordingPaused(true)
      RecorderState.IDLE -> AudioSystem.notifications?.hideRecording()
    }
  }

  /** Notifying a live JS runtime is best-effort — in the task-removed scenario the JNI
   * dispatch can throw, and that must not undo native work that already completed. */
  private fun dispatchEventToJs(event: AudioEvent) {
    try {
      eventDispatcher.broadcastEvent(event)
    } catch (e: Exception) {
      Log.e(TAG, "Notifying JS of ${event.name} failed: ${e.message}", e)
    }
  }
}
