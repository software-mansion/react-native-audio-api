package com.swmansion.audioapi.system.notification

import android.Manifest
import android.annotation.SuppressLint
import android.app.Notification
import android.content.Context
import android.content.IntentFilter
import android.util.Log
import androidx.annotation.RequiresPermission
import androidx.core.app.NotificationManagerCompat
import com.swmansion.audioapi.system.AudioEventDispatcher
import com.swmansion.audioapi.system.BroadcastSubscription
import com.swmansion.audioapi.system.ForegroundServiceManager
import com.swmansion.audioapi.system.LogTag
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
  private val eventDispatcher: AudioEventDispatcher,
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
    val recordingReceiver = RecordingNotificationReceiver(eventDispatcher, ::recordingNativePauseControl)
    subscriptions =
      listOf(
        BroadcastSubscription(context, PlaybackNotificationReceiver(eventDispatcher), playbackFilter, exported = false),
        BroadcastSubscription(context, recordingReceiver, recordingFilter, exported = false),
      )
  }

  /**
   * Shows the notification, creating it when not shown ([type] matters only then), or updates it.
   * A notification that starts showing also keeps the foreground service up. Throws when the
   * notification cannot be built, so the caller can report it to JS.
   */
  @Synchronized
  @RequiresPermission(Manifest.permission.POST_NOTIFICATIONS)
  fun show(
    type: String,
    key: String,
    options: Map<String, Any?>?,
  ) {
    notifications[key]?.let { shown ->
      displayNotification(shown.notificationId, shown.show(options))
      return
    }

    val notification = createNotification(type, key)
    val built =
      try {
        notification.show(options)
      } catch (e: Exception) {
        // Never stored, so nothing else would release what the failed build created.
        runCatching { notification.hide() }.exceptionOrNull()?.let(e::addSuppressed)
        throw e
      }
    notifications[key] = notification
    displayNotification(notification.notificationId, built)
    ForegroundServiceManager.subscribe(notification)
  }

  @Synchronized
  fun hide(key: String) {
    val notification = notifications.remove(key) ?: return

    try {
      cancelNotification(notification.notificationId)
      notification.hide()
    } catch (e: Exception) {
      Log.e(TAG, "Error hiding notification $key: ${e.message}", e)
    } finally {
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
    val recordingNotification = shownRecording() ?: return
    displayNotification(RecordingNotification.ID, recordingNotification.rebuildWithPausedState(paused))
  }

  @Synchronized
  private fun recordingNativePauseControl(): Boolean? = shownRecording()?.nativePauseControl

  /** Also stops the foreground service. */
  @Synchronized
  fun release() {
    notifications.keys.toList().forEach(::hide)
    builtNotifications.clear()

    ForegroundServiceManager.cleanup()
  }

  private fun keyOf(notificationId: Int): String? = notifications.entries.firstOrNull { it.value.notificationId == notificationId }?.key

  private fun shownRecording(): RecordingNotification? = notifications.values.firstNotNullOfOrNull { it as? RecordingNotification }

  private fun createNotification(
    type: String,
    key: String,
  ): BaseNotification =
    when (type) {
      "playback" -> {
        lateinit var playback: PlaybackNotification
        playback = PlaybackNotification(context, eventDispatcher, artworkLoader) { redisplayIfShown(key, playback, it) }
        playback
      }
      "recording" -> RecordingNotification(context)
      else -> throw IllegalArgumentException("Unknown notification type: $type")
    }

  /** A hide followed by a show under the same key leaves a new instance there, which [source] must not overwrite. */
  @Synchronized
  @SuppressLint("MissingPermission")
  private fun redisplayIfShown(
    key: String,
    source: BaseNotification,
    notification: Notification,
  ) {
    if (notifications[key] !== source) return
    displayNotification(source.notificationId, notification)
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
