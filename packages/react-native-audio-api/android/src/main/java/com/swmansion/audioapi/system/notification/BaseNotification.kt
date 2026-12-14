package com.swmansion.audioapi.system.notification

import android.app.Notification

/**
 * A notification [AudioNotifications] posts, cancels, and keeps the foreground service up for. One
 * instance lives from the show that posts it to the hide that cancels it, never longer.
 */
interface BaseNotification {
  /** The ID it is posted under. */
  val notificationId: Int

  /** Builds it from [options] (null keeps the previous ones), creating what it needs on the first call. */
  fun show(options: Map<String, Any?>?): Notification

  /**
   * Releases what [show] created, also after a [show] that threw. [AudioNotifications] has already
   * cancelled the notification and drops the instance afterwards.
   */
  fun hide() = Unit
}
