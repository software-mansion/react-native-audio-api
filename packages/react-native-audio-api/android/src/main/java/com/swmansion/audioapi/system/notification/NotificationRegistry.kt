package com.swmansion.audioapi.system.notification

import android.annotation.SuppressLint
import android.app.Notification
import android.content.Context
import android.util.Log
import androidx.annotation.RequiresPermission
import androidx.core.app.NotificationManagerCompat
import com.facebook.react.bridge.ReadableMap
import com.swmansion.audioapi.LogTag
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.ForegroundServiceManager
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
   * Shows the notification, creating it on the first call ([type] matters only then), or updates it
   * when already shown. A notification that starts showing also keeps the foreground service up.
   * Throws when the notification cannot be built, so the caller can report it to JS.
   */
  @Synchronized
  @RequiresPermission(android.Manifest.permission.POST_NOTIFICATIONS)
  fun showNotification(
    key: String,
    type: String,
    options: ReadableMap?,
  ) {
    val notification = notifications.getOrPut(key) { createNotification(type, key) }
    displayNotification(notification.notificationId, notification.show(options))

    if (activeNotifications.add(key)) {
      ForegroundServiceManager.subscribe(notification)
    }
  }

  @Synchronized
  fun hideNotification(key: String) {
    val notification = notifications[key] ?: return
    if (key !in activeNotifications) {
      return
    }

    try {
      cancelNotification(notification.notificationId)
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
    keyOf(id)?.let(::hideNotification)
  }

  /** Re-posts the shown recording notification with a new paused state, keeping its other options. */
  @Synchronized
  @SuppressLint("MissingPermission")
  fun updateRecordingNotificationPausedState(paused: Boolean) {
    val key = keyOf(RecordingNotification.ID)?.takeIf { it in activeNotifications } ?: return
    val recordingNotification = notifications[key] as? RecordingNotification ?: return
    displayNotification(RecordingNotification.ID, recordingNotification.rebuildWithPausedState(paused))
  }

  private fun keyOf(notificationId: Int): String? = notifications.entries.firstOrNull { it.value.notificationId == notificationId }?.key

  private fun createNotification(
    type: String,
    key: String,
  ): BaseNotification =
    when (type) {
      "playback" -> PlaybackNotification(context, emitter, artworkLoader) { redisplayIfActive(key, it) }
      "recording" -> RecordingNotification(context, emitter)
      else -> throw IllegalArgumentException("Unknown notification type: $type")
    }

  @Synchronized
  fun isNotificationActive(key: String): Boolean = key in activeNotifications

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
    val notificationId = notifications[key]?.notificationId ?: return
    displayNotification(notificationId, notification)
  }

  /** Also reached from the artwork redisplay on the native-modules thread, so a failure is only logged. */
  @RequiresPermission(android.Manifest.permission.POST_NOTIFICATIONS)
  private fun displayNotification(
    id: Int,
    notification: Notification,
  ) {
    try {
      // Kept for the foreground service, which starts with the last one posted.
      builtNotifications[id] = notification
      NotificationManagerCompat.from(context).notify(id, notification)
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
