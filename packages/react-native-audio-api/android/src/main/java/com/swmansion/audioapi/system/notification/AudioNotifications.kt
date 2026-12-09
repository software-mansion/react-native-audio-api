package com.swmansion.audioapi.system.notification

import android.Manifest
import android.app.NotificationChannel
import android.app.NotificationManager
import android.content.Context
import android.content.IntentFilter
import android.os.Build
import androidx.annotation.RequiresApi
import androidx.annotation.RequiresPermission
import androidx.core.app.NotificationCompat
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.BroadcastSubscription
import com.swmansion.audioapi.system.ForegroundServiceManager
import com.swmansion.audioapi.system.SystemSubscription

/** The playback and recording notifications, their channel, and the foreground service they keep up. */
class AudioNotifications(
  context: Context,
  emitter: AudioEventEmitter,
  private val artworkLoader: ArtworkLoader,
) {
  companion object {
    const val CHANNEL_ID = "react-native-audio-api"
  }

  private val registry: NotificationRegistry

  /** Registered for the module's lifetime by the owner. */
  val subscriptions: List<SystemSubscription>

  init {
    ForegroundServiceManager.initialize(context)
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
      createChannel(context)
    }
    registry = NotificationRegistry(context, emitter, artworkLoader)

    val playbackFilter =
      IntentFilter(PlaybackNotification.MEDIA_BUTTON).apply {
        addAction(PlaybackNotificationReceiver.ACTION_NOTIFICATION_DISMISSED)
        addAction(PlaybackNotificationReceiver.ACTION_SKIP_FORWARD)
        addAction(PlaybackNotificationReceiver.ACTION_SKIP_BACKWARD)
      }
    subscriptions = listOf(BroadcastSubscription(context, PlaybackNotificationReceiver(emitter), playbackFilter, exported = false))
  }

  /** Runs [action] on the thread [show], [hide] and [isActive] must be called on; see [ArtworkLoader.post]. */
  fun post(action: () -> Unit) = artworkLoader.post(action)

  @RequiresPermission(Manifest.permission.POST_NOTIFICATIONS)
  fun show(
    type: String,
    key: String,
    options: Map<String, Any?>?,
  ) = registry.showNotification(key, type, options)

  fun hide(key: String) = registry.hideNotification(key)

  /** Used by the notification stop action, which also unwinds the foreground service through the registry. */
  fun hideRecording() = registry.hideNotification(RecordingNotification.ID)

  /** Used by native-initiated pause/resume, which has no JS to supply options for [show]. */
  fun setRecordingPaused(paused: Boolean) = registry.updateRecordingNotificationPausedState(paused)

  fun isActive(key: String): Boolean = registry.isNotificationActive(key)

  /** Also stops the foreground service. */
  fun release() = registry.cleanup()

  @RequiresApi(Build.VERSION_CODES.O)
  private fun createChannel(context: Context) {
    val channel =
      NotificationChannel(CHANNEL_ID, "Audio manager", NotificationManager.IMPORTANCE_LOW).apply {
        description = "Audio manager"
        setShowBadge(false)
        lockscreenVisibility = NotificationCompat.VISIBILITY_PUBLIC
      }
    (context.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager).createNotificationChannel(channel)
  }
}
