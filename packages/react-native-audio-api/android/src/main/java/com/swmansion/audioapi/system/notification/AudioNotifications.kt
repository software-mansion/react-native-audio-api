package com.swmansion.audioapi.system.notification

import android.Manifest
import android.content.Context
import android.content.IntentFilter
import androidx.annotation.RequiresPermission
import com.facebook.react.bridge.ReadableMap
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.BroadcastSubscription
import com.swmansion.audioapi.system.ForegroundServiceManager
import com.swmansion.audioapi.system.SystemSubscription

/** The playback and recording notifications and the foreground service they keep up. */
class AudioNotifications(
  context: Context,
  emitter: AudioEventEmitter,
  artworkLoader: ArtworkLoader,
) {
  private val registry: NotificationRegistry

  /** Registered for the module's lifetime by the owner. */
  val subscriptions: List<SystemSubscription>

  init {
    ForegroundServiceManager.initialize(context)
    registry = NotificationRegistry(context, emitter, artworkLoader)

    val playbackFilter =
      IntentFilter(PlaybackNotification.MEDIA_BUTTON).apply {
        addAction(PlaybackNotificationReceiver.ACTION_NOTIFICATION_DISMISSED)
        addAction(PlaybackNotificationReceiver.ACTION_SKIP_FORWARD)
        addAction(PlaybackNotificationReceiver.ACTION_SKIP_BACKWARD)
      }
    subscriptions = listOf(BroadcastSubscription(context, PlaybackNotificationReceiver(emitter), playbackFilter, exported = false))
  }

  @RequiresPermission(Manifest.permission.POST_NOTIFICATIONS)
  fun show(
    type: String,
    key: String,
    options: ReadableMap?,
  ) = registry.showNotification(key, type, options)

  fun hide(key: String) = registry.hideNotification(key)

  /** Used by the notification stop action, which also unwinds the foreground service through the registry. */
  fun hideRecording() = registry.hideNotification(RecordingNotification.ID)

  /** Used by native-initiated pause/resume, which has no JS to supply options for [show]. */
  fun setRecordingPaused(paused: Boolean) = registry.updateRecordingNotificationPausedState(paused)

  fun isActive(key: String): Boolean = registry.isNotificationActive(key)

  /** Also stops the foreground service. */
  fun release() = registry.cleanup()
}
