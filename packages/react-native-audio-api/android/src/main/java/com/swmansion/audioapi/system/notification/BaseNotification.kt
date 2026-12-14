package com.swmansion.audioapi.system.notification

import android.app.Notification
import com.facebook.react.bridge.ReadableMap

/** A notification [AudioNotifications] posts, cancels, and keeps the foreground service up for. */
interface BaseNotification {
  /** The ID it is posted under. */
  val notificationId: Int

  /** Builds it from [options] (null keeps the previous ones), creating what it needs on the first call. */
  fun show(options: ReadableMap?): Notification

  /** Releases what [show] created; [AudioNotifications] has already cancelled the notification. */
  fun hide()
}
