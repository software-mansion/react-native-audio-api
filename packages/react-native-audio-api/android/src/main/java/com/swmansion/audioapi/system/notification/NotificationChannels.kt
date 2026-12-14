package com.swmansion.audioapi.system.notification

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.content.Context
import android.os.Build

object NotificationChannels {
  /** Low importance, so its notifications never pop up and never make a sound. */
  fun create(
    context: Context,
    id: String,
    name: String,
    description: String,
    showBadge: Boolean,
  ) {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
    val channel =
      NotificationChannel(id, name, NotificationManager.IMPORTANCE_LOW).apply {
        this.description = description
        setShowBadge(showBadge)
        lockscreenVisibility = Notification.VISIBILITY_PUBLIC
      }
    context.getSystemService(NotificationManager::class.java).createNotificationChannel(channel)
  }
}
