package com.swmansion.audioapi.system.notification

import android.Manifest
import android.annotation.SuppressLint
import android.app.Notification
import android.content.Context
import android.content.IntentFilter
import android.util.Log
import androidx.annotation.RequiresPermission
import androidx.core.app.NotificationManagerCompat
import com.facebook.react.bridge.ReadableMap
import com.swmansion.audioapi.LogTag
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.BroadcastSubscription
import com.swmansion.audioapi.system.ForegroundServiceManager
import com.swmansion.audioapi.system.SystemSubscription
import java.util.concurrent.ConcurrentHashMap

/**
 * Re-posts a notification whose content changed after [BaseNotification.show] returned, such as
 * artwork that finished loading asynchronously.
 */
fun interface NotificationRedisplay {
  fun redisplay(notification: Notification)
}

/** The playback and recording notifications and the foreground service they keep up. */
class AudioNotifications(
  private val context: Context,
  private val emitter: AudioEventEmitter,
  private val artworkLoader: ArtworkLoader,
) {
  companion object {
    private const val TAG = LogTag.PREFIX + "AudioNotifications"

    // Store last built notifications for foreground service access. Concurrent because
    // CentralizedForegroundService reads it on its main thread, outside the instance monitor.
    private val builtNotifications = ConcurrentHashMap<Int, Notification>()

    fun getBuiltNotification(notificationId: Int): Notification? = builtNotifications[notificationId]
  }

  private val notifications = HashMap<String, BaseNotification>()
  private val activeNotifications = mutableSetOf<String>()

  /** Registered for the module's lifetime by the owner. */
  val subscriptions: List<SystemSubscription>

  init {
    ForegroundServiceManager.initialize(context)

    val playbackFilter =
      IntentFilter(PlaybackNotification.MEDIA_BUTTON).apply {
        addAction(PlaybackNotificationReceiver.ACTION_NOTIFICATION_DISMISSED)
        addAction(PlaybackNotificationReceiver.ACTION_SKIP_FORWARD)
        addAction(PlaybackNotificationReceiver.ACTION_SKIP_BACKWARD)
      }
    val recordingFilter =
      IntentFilter().apply {
        addAction(RecordingNotificationReceiver.ACTION_PAUSE)
        addAction(RecordingNotificationReceiver.ACTION_RESUME)
        addAction(RecordingNotificationReceiver.ACTION_STOP)
        addAction(RecordingNotificationReceiver.ACTION_DISMISSED)
      }
    val recordingReceiver = RecordingNotificationReceiver(emitter, ::recordingNativePauseControl)
    subscriptions =
      listOf(
        BroadcastSubscription(context, PlaybackNotificationReceiver(emitter), playbackFilter, exported = false),
        BroadcastSubscription(context, recordingReceiver, recordingFilter, exported = false),
      )
  }

  /**
   * Shows the notification, creating it on the first call ([type] matters only then), or updates it
   * when already shown. A notification that starts showing also keeps the foreground service up.
   * Throws when the notification cannot be built, so the caller can report it to JS.
   */
  @Synchronized
  @RequiresPermission(Manifest.permission.POST_NOTIFICATIONS)
  fun show(
    type: String,
    key: String,
    options: ReadableMap?,
  ) {
    val notification = notifications.getOrPut(key) { createNotification(type, key) }
    displayNotification(notification.notificationId, notification.show(options))

    if (activeNotifications.add(key)) {
      ForegroundServiceManager.subscribe(notification)
    }
  }

  @Synchronized
  fun hide(key: String) {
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

  /** Used by the notification stop action, which also unwinds the foreground service through [hide]. */
  @Synchronized
  fun hideRecording() {
    keyOf(RecordingNotification.ID)?.let(::hide)
  }

  /** Used by native-initiated pause/resume, which has no JS to supply options for [show]. */
  @Synchronized
  @SuppressLint("MissingPermission")
  fun setRecordingPaused(paused: Boolean) {
    val key = keyOf(RecordingNotification.ID)?.takeIf { it in activeNotifications } ?: return
    val recordingNotification = notifications[key] as? RecordingNotification ?: return
    displayNotification(RecordingNotification.ID, recordingNotification.rebuildWithPausedState(paused))
  }

  /** The receiver's actions only come from a shown notification, so the hidden case is never asked. */
  @Synchronized
  private fun recordingNativePauseControl(): Boolean =
    keyOf(RecordingNotification.ID)?.let { notifications[it] as? RecordingNotification }?.nativePauseControl ?: true

  @Synchronized
  fun isActive(key: String): Boolean = key in activeNotifications

  /** Also stops the foreground service. */
  @Synchronized
  fun release() {
    notifications.keys.toList().forEach(::hide)
    notifications.clear()
    activeNotifications.clear()
    builtNotifications.clear()

    ForegroundServiceManager.cleanup()
  }

  private fun keyOf(notificationId: Int): String? = notifications.entries.firstOrNull { it.value.notificationId == notificationId }?.key

  private fun createNotification(
    type: String,
    key: String,
  ): BaseNotification =
    when (type) {
      "playback" -> PlaybackNotification(context, emitter, artworkLoader) { redisplayIfActive(key, it) }
      "recording" -> RecordingNotification(context)
      else -> throw IllegalArgumentException("Unknown notification type: $type")
    }

  @Synchronized
  @SuppressLint("MissingPermission")
  private fun redisplayIfActive(
    key: String,
    notification: Notification,
  ) {
    if (!isActive(key)) return
    val notificationId = notifications[key]?.notificationId ?: return
    displayNotification(notificationId, notification)
  }

  /** Also reached from the artwork redisplay on the native-modules thread, so a failure is only logged. */
  @RequiresPermission(Manifest.permission.POST_NOTIFICATIONS)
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
