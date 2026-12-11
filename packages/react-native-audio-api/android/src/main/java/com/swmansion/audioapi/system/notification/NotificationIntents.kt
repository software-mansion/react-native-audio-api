package com.swmansion.audioapi.system.notification

import android.app.PendingIntent
import android.content.Context
import android.content.Intent

/** The pending intents the notifications hand to the system UI, which fires them as this app. */
object NotificationIntents {
  /**
   * Delivers [intent] to this app's receivers only. Each [requestCode] is a separate pending intent;
   * a later call with the same one replaces its extras.
   */
  fun broadcast(
    context: Context,
    intent: Intent,
    requestCode: Int,
  ): PendingIntent =
    PendingIntent.getBroadcast(
      context,
      requestCode,
      intent.setPackage(context.packageName),
      PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
    )

  /** Opens the app as its launcher icon does, after [configure]; null when the app has no launcher activity. */
  fun launchApp(
    context: Context,
    requestCode: Int,
    configure: Intent.() -> Unit = {},
  ): PendingIntent? {
    val launchIntent = context.packageManager.getLaunchIntentForPackage(context.packageName) ?: return null
    return PendingIntent.getActivity(
      context,
      requestCode,
      launchIntent.apply(configure),
      PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
    )
  }
}
