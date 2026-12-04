package com.swmansion.audioapi.system.notification

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.util.Log
import com.swmansion.audioapi.AudioAPIModule
import com.swmansion.audioapi.LogTag
import com.swmansion.audioapi.system.AudioEvent
import com.swmansion.audioapi.system.AudioSystem
import com.swmansion.audioapi.system.NativeRecorderControl
import com.swmansion.audioapi.system.RecorderState
import java.util.concurrent.Executors

class RecordingNotificationReceiver(
  private val module: AudioAPIModule,
  /** Whether the pause and resume actions act on the recorder, or only notify JS and leave it to the app. */
  private val nativePauseControl: () -> Boolean,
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
    when (intent.action) {
      ACTION_PAUSE -> {
        if (nativePauseControl()) {
          applyToRecorder(
            action = NativeRecorderControl::pause,
            intendedState = RecorderState.PAUSED,
            event = AudioEvent.RECORDING_NOTIFICATION_PAUSE,
          )
        } else {
          dispatchEventToJs(AudioEvent.RECORDING_NOTIFICATION_PAUSE)
        }
      }

      ACTION_RESUME -> {
        if (nativePauseControl()) {
          applyToRecorder(
            action = NativeRecorderControl::resume,
            intendedState = RecorderState.RECORDING,
            event = AudioEvent.RECORDING_NOTIFICATION_RESUME,
          )
        } else {
          dispatchEventToJs(AudioEvent.RECORDING_NOTIFICATION_RESUME)
        }
      }

      ACTION_STOP -> {
        stopRecording()
      }

      ACTION_DISMISSED -> {
        if (intent.getBooleanExtra(EXTRA_DISMISS_STOPS_RECORDING, false)) {
          stopRecording()
        } else {
          restoreWhileRecording()
        }
      }
    }
  }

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
  private fun restoreWhileRecording() {
    val pendingResult = goAsync()
    controlExecutor.execute {
      try {
        when (NativeRecorderControl.currentState()) {
          RecorderState.RECORDING -> AudioSystem.notificationsIfReady?.setRecordingPaused(false)
          RecorderState.PAUSED -> AudioSystem.notificationsIfReady?.setRecordingPaused(true)
          RecorderState.IDLE -> Unit
        }
      } catch (e: LinkageError) {
        Log.e(TAG, "Native library unavailable, cannot restore the recording notification: ${e.message}", e)
      } catch (e: Exception) {
        Log.e(TAG, "Error while restoring the dismissed recording notification: ${e.message}", e)
      } finally {
        pendingResult.finish()
      }
    }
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
  ) {
    val pendingResult = goAsync()
    controlExecutor.execute {
      try {
        val state = action()
        renderNotification(state)
        if (state == intendedState) {
          dispatchEventToJs(event)
        }
      } catch (e: LinkageError) {
        Log.e(TAG, "Native library unavailable, cannot handle ${event.name}: ${e.message}", e)
      } catch (e: Exception) {
        Log.e(TAG, "Error while handling ${event.name} on the recorder: ${e.message}", e)
      } finally {
        pendingResult.finish()
      }
    }
  }

  private fun renderNotification(state: RecorderState) {
    when (state) {
      RecorderState.RECORDING -> AudioSystem.notificationsIfReady?.setRecordingPaused(false)
      RecorderState.PAUSED -> AudioSystem.notificationsIfReady?.setRecordingPaused(true)
      RecorderState.IDLE -> AudioSystem.notificationsIfReady?.hideRecording()
    }
  }

  /** Notifying a live JS runtime is best-effort — in the task-removed scenario the JNI
   * dispatch can throw, and that must not undo native work that already completed. */
  private fun dispatchEventToJs(event: AudioEvent) {
    try {
      module.invokeHandlerWithEventNameAndEventBody(event.ordinal, mapOf())
    } catch (e: Exception) {
      Log.e(TAG, "Notifying JS of ${event.name} failed: ${e.message}", e)
    }
  }
}
