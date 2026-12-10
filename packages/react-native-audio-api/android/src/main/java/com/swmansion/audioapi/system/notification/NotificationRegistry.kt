package com.swmansion.audioapi.system.notification

import android.annotation.SuppressLint
import android.app.Notification
import android.content.Context
import android.util.Log
import androidx.annotation.RequiresPermission
import androidx.core.app.NotificationManagerCompat
import com.swmansion.audioapi.LogTag
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.ForegroundServiceManager
import com.swmansion.audioapi.system.RecorderState
import java.util.concurrent.ConcurrentHashMap

/**
 * Re-posts a notification whose content changed after [BaseNotification.show] returned, such as
 * artwork that finished loading asynchronously.
 */
fun interface NotificationRedisplay {
  fun redisplay(notification: Notification)
}

/**
 * Central notification registry that manages multiple notification instances.
 * Automatically handles foreground service lifecycle based on active notifications.
 */
class NotificationRegistry(
  private val context: Context,
  private val emitter: AudioEventEmitter,
  private val artworkLoader: ArtworkLoader,
) {
  companion object {
    private const val TAG = LogTag.PREFIX + "NotificationRegistry"

    // Store last built notifications for foreground service access. Concurrent because
    // CentralizedForegroundService reads it on its main thread, outside the registry monitor.
    private val builtNotifications = ConcurrentHashMap<Int, Notification>()

    fun getBuiltNotification(notificationId: Int): Notification? = builtNotifications[notificationId]
  }

  private val notifications = HashMap<String, BaseNotification>()
  private val activeNotifications = mutableSetOf<String>()

  /**
   * Show or update a notification.
   * Automatically creates the notification instance on first call.
   * If notification is not visible, it will be shown and subscribed to foreground service.
   * If already visible, it will be updated.
   *
   * @param key The unique identifier of the notification
   * @param type The type of notification (only used for first creation)
   * @param options Configuration options from JavaScript
   */
  @Synchronized
  @RequiresPermission(android.Manifest.permission.POST_NOTIFICATIONS)
  fun showNotification(
    key: String,
    type: String,
    options: Map<String, Any?>?,
  ) {
    val notification = notifications.getOrPut(key) { createNotification(type, key) }

    try {
      val wasActive = isNotificationActive(key)

      // Build/update the notification
      val builtNotification = notification.show(options)
      displayNotification(notification.getNotificationId(), builtNotification)

      // Subscribe to foreground service if not already active
      if (!wasActive) {
        ForegroundServiceManager.subscribe(notification)
        activeNotifications += key
        Log.d(TAG, "Showing notification: $key (subscribed to foreground service)")
      } else {
        Log.d(TAG, "Updating notification: $key")
      }
    } catch (e: Exception) {
      Log.e(TAG, "Error showing notification $key: ${e.message}", e)
    }
  }

  @Synchronized
  fun hideNotification(key: String) {
    val notification = notifications[key] ?: return
    if (key !in activeNotifications) {
      return
    }

    try {
      cancelNotification(notification.getNotificationId())
      notification.hide()
    } catch (e: Exception) {
      Log.e(TAG, "Error hiding notification $key: ${e.message}", e)
    } finally {
      activeNotifications -= key
      ForegroundServiceManager.unsubscribe(notification)
    }
  }

  @Synchronized
  fun hideNotification(id: Int) {
    notifications.entries
      .firstOrNull { it.value.getNotificationId() == id }
      ?.let { hideNotification(it.key) }
  }

  /** Renders a recorder state no JS supplied options for: an action on the recording notification changed it. */
  fun showRecorderState(state: RecorderState) =
    when (state) {
      RecorderState.RECORDING -> updateRecordingNotificationPausedState(false)
      RecorderState.PAUSED -> updateRecordingNotificationPausedState(true)
      RecorderState.IDLE -> hideNotification(RecordingNotification.ID)
    }

  /**
   * Rebuild and re-post the recording notification with a new paused state.
   */
  @Synchronized
  @SuppressLint("MissingPermission")
  fun updateRecordingNotificationPausedState(paused: Boolean) {
    val entry =
      notifications.entries.firstOrNull {
        it.value.getNotificationId() == RecordingNotification.ID
      } ?: return
    if (entry.key !in activeNotifications) {
      return
    }
    val recordingNotification = entry.value as? RecordingNotification ?: return
    displayNotification(RecordingNotification.ID, recordingNotification.rebuildWithPausedState(paused))
  }

  /**
   * Create a notification instance.
   *
   * @param type The type of notification to create
   * @param key Unique identifier for this notification
   */
  private fun createNotification(
    type: String,
    key: String,
  ): BaseNotification {
    val notification =
      when (type) {
        "playback" -> {
          PlaybackNotification(
            context,
            emitter,
            PlaybackNotification.ID,
            "audio_playback",
            artworkLoader,
          ) { redisplayIfActive(key, it) }
        }

        "recording" -> {
          RecordingNotification(
            context,
            emitter,
            RecordingNotification.ID,
            "audio_recording4",
            ::showRecorderState,
          )
        }

        else -> {
          throw IllegalArgumentException("Unknown notification type: $type")
        }
      }

    Log.d(TAG, "Created notification: $key (type: $type)")
    return notification
  }

  /**
   * Destroy and cleanup a notification.
   *
   * @param key The unique identifier of the notification
   */
  @Synchronized
  fun destroyNotification(key: String) {
    hideNotification(key)
    notifications.remove(key)
    activeNotifications.remove(key)
    Log.d(TAG, "Destroyed notification: $key")
  }

  /**
   * Check if a notification is currently active.
   */
  @Synchronized
  fun isNotificationActive(key: String): Boolean = key in activeNotifications

  /**
   * Get all registered notification keys.
   */
  @Synchronized
  fun getRegisteredKeys(): Set<String> = notifications.keys.toSet()

  /**
   * Cleanup all notifications.
   */
  @Synchronized
  fun cleanup() {
    notifications.keys.toList().forEach { key ->
      hideNotification(key)
    }
    notifications.clear()
    activeNotifications.clear()
    builtNotifications.clear()

    // Cleanup foreground service manager
    ForegroundServiceManager.cleanup()

    Log.d(TAG, "Cleaned up all notifications")
  }

  @Synchronized
  @SuppressLint("MissingPermission")
  private fun redisplayIfActive(
    key: String,
    notification: Notification,
  ) {
    if (!isNotificationActive(key)) return
    val notificationId = notifications[key]?.getNotificationId() ?: return
    displayNotification(notificationId, notification)
  }

  @RequiresPermission(android.Manifest.permission.POST_NOTIFICATIONS)
  private fun displayNotification(
    id: Int,
    notification: Notification,
  ) {
    Log.d(TAG, "Displaying notification with ID: $id")
    try {
      // Store notification for foreground service access
      builtNotifications[id] = notification

      NotificationManagerCompat.from(context).notify(id, notification)
      Log.d(TAG, "Notification posted successfully with ID: $id")
    } catch (e: Exception) {
      Log.e(TAG, "Error posting notification: ${e.message}", e)
    }
  }

  private fun cancelNotification(id: Int) {
    // Drop the stored notification first so the foreground service can no longer pick
    // it up, even when the released React context prevents the system-side cancel.
    builtNotifications.remove(id)
    NotificationManagerCompat.from(context).cancel(id)
  }
}
