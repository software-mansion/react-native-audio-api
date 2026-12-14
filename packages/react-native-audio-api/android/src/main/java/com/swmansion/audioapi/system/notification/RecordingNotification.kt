package com.swmansion.audioapi.system.notification

import android.app.Notification
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.graphics.drawable.Icon
import android.net.Uri
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import com.facebook.react.bridge.ReadableMap
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.notification.state.RecordingNotificationState

class RecordingNotification(
  private val context: Context,
  private val emitter: AudioEventEmitter,
) : BaseNotification {
  override val notificationId = ID

  companion object {
    const val ID = 200
    private const val CHANNEL_ID = "audio_recording4"

    private const val REQUEST_CODE_CONTENT = 2000
    private const val REQUEST_CODE_PAUSE = 2001
    private const val REQUEST_CODE_RESUME = 2002
    private const val REQUEST_CODE_STOP = 2003
    private const val REQUEST_CODE_DISMISSED = 2004
  }

  /** Replaced whole by [hide]; the receiver reads it through `this`, so it always sees the current one. */
  @Volatile
  private var state = RecordingNotificationState()

  private fun initializeNotification() {
    if (state.receiver != null) {
      return
    }

    NotificationChannels.create(
      context,
      CHANNEL_ID,
      name = "Recording Audio",
      description = "Notifications for ongoing audio recordings",
      showBadge = true,
    )
    val receiver = RecordingNotificationReceiver(emitter) { state.nativePauseControl }
    val filter =
      IntentFilter().apply {
        addAction(RecordingNotificationReceiver.ACTION_PAUSE)
        addAction(RecordingNotificationReceiver.ACTION_RESUME)
        addAction(RecordingNotificationReceiver.ACTION_STOP)
        addAction(RecordingNotificationReceiver.ACTION_DISMISSED)
      }
    ContextCompat.registerReceiver(
      context,
      receiver,
      filter,
      ContextCompat.RECEIVER_NOT_EXPORTED,
    )
    // Published only once registered: a non-null receiver is what skips registration next time.
    state.receiver = receiver
  }

  override fun show(options: ReadableMap?): Notification {
    initializeNotification()
    parseMapFromRN(options)
    return buildNotification()
  }

  /**
   * Rebuilds with an updated paused flag, leaving the sticky RN options untouched.
   */
  fun rebuildWithPausedState(paused: Boolean): Notification {
    state.paused = paused
    return buildNotification()
  }

  private fun buildNotification(): Notification {
    val builder =
      NotificationCompat
        .Builder(context, CHANNEL_ID)
        .setOngoing(!state.dismissible)
        .setOnlyAlertOnce(true)
        .setVisibility(NotificationCompat.VISIBILITY_PUBLIC)
        .setContentTitle(state.title)
        .setContentText(state.contentText)
        .setSmallIcon(
          resolveDrawable(state.smallIconResourceName) ?: android.R.drawable.ic_btn_speak_now,
        )

    resolveDrawable(state.largeIconResourceName)?.let {
      builder.setLargeIcon(Icon.createWithResource(context, it))
    }
    state.backgroundColor?.let { builder.setColor(it) }

    setupContentIntent(builder)
    setupActions(builder)
    setupDeleteIntent(builder)
    setupChronometer(builder)

    return builder.build()
  }

  private fun setupContentIntent(builder: NotificationCompat.Builder) {
    val deepLinkUri = state.deepLinkUri
    NotificationIntents
      .launchApp(context, REQUEST_CODE_CONTENT) {
        if (deepLinkUri != null) {
          action = Intent.ACTION_VIEW
          removeCategory(Intent.CATEGORY_LAUNCHER)
          data = Uri.parse(deepLinkUri)
        }
      }?.let(builder::setContentIntent)
  }

  private fun setupActions(builder: NotificationCompat.Builder) {
    builder.addAction(
      if (state.paused) {
        createAction(RecordingNotificationReceiver.ACTION_RESUME, REQUEST_CODE_RESUME, state.resumeActionTitle ?: "Resume")
      } else {
        createAction(RecordingNotificationReceiver.ACTION_PAUSE, REQUEST_CODE_PAUSE, state.pauseActionTitle ?: "Pause")
      },
    )
    if (state.showStopAction) {
      builder.addAction(createAction(RecordingNotificationReceiver.ACTION_STOP, REQUEST_CODE_STOP, state.stopActionTitle ?: "Stop"))
    }
  }

  private fun setupDeleteIntent(builder: NotificationCompat.Builder) {
    val dismissed =
      Intent(RecordingNotificationReceiver.ACTION_DISMISSED)
        .putExtra(RecordingNotificationReceiver.EXTRA_DISMISS_STOPS_RECORDING, state.dismissible)
    builder.setDeleteIntent(NotificationIntents.broadcast(context, dismissed, REQUEST_CODE_DISMISSED))
  }

  private fun createAction(
    action: String,
    requestCode: Int,
    title: String,
  ): NotificationCompat.Action = NotificationCompat.Action(null, title, NotificationIntents.broadcast(context, Intent(action), requestCode))

  // The system chronometer always ticks against wall time, so the recording's paused
  // spans are carved out by shifting the base (`startedAtMs`) forward on each resume.
  private fun setupChronometer(builder: NotificationCompat.Builder) {
    val now = System.currentTimeMillis()

    if (state.usesChronometer && !state.paused) {
      if (state.startedAtMs == null) {
        state.startedAtMs = now
      }
      state.pausedAtMs?.let { pausedAt ->
        state.startedAtMs = state.startedAtMs!! + (now - pausedAt)
        state.pausedAtMs = null
      }
      builder
        .setWhen(state.startedAtMs!!)
        .setShowWhen(true)
        .setUsesChronometer(true)
    } else {
      if (state.usesChronometer && state.paused && state.pausedAtMs == null) {
        state.pausedAtMs = now
      }
      builder
        .setUsesChronometer(false)
        .setShowWhen(false)
    }
  }

  private fun resolveDrawable(resourceName: String?): Int? {
    if (resourceName == null) {
      return null
    }
    val resourceId = context.resources.getIdentifier(resourceName, "drawable", context.packageName)
    return if (resourceId != 0) resourceId else null
  }

  private fun parseMapFromRN(options: ReadableMap?) {
    state.title = options.stringOr("title", state.title ?: "Recording Audio")
    state.contentText = options.stringOr("contentText", state.contentText ?: "Audio recording is in progress/paused")
    state.smallIconResourceName = options.stringOr("smallIconResourceName", state.smallIconResourceName)
    state.largeIconResourceName = options.stringOr("largeIconResourceName", state.largeIconResourceName)
    state.backgroundColor = options.intOr("color", state.backgroundColor)
    state.showStopAction = options.boolOr("showStopAction", state.showStopAction)
    state.dismissible = options.boolOr("dismissible", state.dismissible)
    state.pauseActionTitle = options.stringOr("pauseActionTitle", state.pauseActionTitle)
    state.resumeActionTitle = options.stringOr("resumeActionTitle", state.resumeActionTitle)
    state.stopActionTitle = options.stringOr("stopActionTitle", state.stopActionTitle)
    state.deepLinkUri = options.stringOr("deepLinkUri", state.deepLinkUri)
    state.usesChronometer = options.boolOr("usesChronometer", state.usesChronometer)
    state.nativePauseControl = options.boolOr("nativePauseControl", state.nativePauseControl)
    state.paused = options.boolOr("paused", state.paused)
  }

  private fun ReadableMap?.stringOr(
    key: String,
    fallback: String?,
  ): String? = if (this?.hasKey(key) == true) getString(key) else fallback

  private fun ReadableMap?.boolOr(
    key: String,
    fallback: Boolean,
  ): Boolean = if (this?.hasKey(key) == true) getBoolean(key) else fallback

  private fun ReadableMap?.intOr(
    key: String,
    fallback: Int?,
  ): Int? = if (this?.hasKey(key) == true) getInt(key) else fallback

  /** The registry has already cancelled the notification. */
  override fun hide() {
    try {
      state.receiver?.let(context::unregisterReceiver)
    } finally {
      state = RecordingNotificationState()
    }
  }
}
