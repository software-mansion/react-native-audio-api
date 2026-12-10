package com.swmansion.audioapi.system.notification

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.graphics.drawable.Icon
import android.net.Uri
import android.os.Build
import android.util.Log
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import com.swmansion.audioapi.LogTag
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.NativeRecorderControl
import com.swmansion.audioapi.system.RecorderState
import com.swmansion.audioapi.system.notification.state.RecordingNotificationState

class RecordingNotification(
  private val context: Context,
  private val emitter: AudioEventEmitter,
  private val notificationId: Int,
  private val channelId: String,
  /** Shows the recorder's state, changed by an action, on this notification; see [RecordingNotificationReceiver]. */
  private val showRecorderState: (RecorderState) -> Unit,
) : BaseNotification {
  companion object {
    private const val TAG = LogTag.PREFIX + "RecordingNotification"
    const val ID = 200

    private const val REQUEST_CODE_CONTENT = 2000
    private const val REQUEST_CODE_PAUSE = 2001
    private const val REQUEST_CODE_RESUME = 2002
    private const val REQUEST_CODE_STOP = 2003
    private const val REQUEST_CODE_DISMISSED = 2004
  }

  private val state = RecordingNotificationState()

  private fun initializeNotification() {
    if (state.initialized) {
      return
    }

    createNotificationChannel(context)
    state.receiver = RecordingNotificationReceiver(emitter, { state.nativePauseControl }, showRecorderState)
    val filter =
      IntentFilter().apply {
        addAction(RecordingNotificationReceiver.ACTION_PAUSE)
        addAction(RecordingNotificationReceiver.ACTION_RESUME)
        addAction(RecordingNotificationReceiver.ACTION_STOP)
        addAction(RecordingNotificationReceiver.ACTION_DISMISSED)
      }
    ContextCompat.registerReceiver(
      context,
      state.receiver,
      filter,
      ContextCompat.RECEIVER_NOT_EXPORTED,
    )
    state.initialized = true
  }

  /** The last chance to finalize an in-progress recording; an AAC finalize is only a flush and close. */
  override fun onServiceDestroyedBySystem() {
    try {
      if (NativeRecorderControl.stop() == RecorderState.IDLE) {
        showRecorderState(RecorderState.IDLE)
      }
    } catch (e: LinkageError) {
      Log.w(TAG, "Native library unavailable, cannot finalize the recording: ${e.message}")
    } catch (e: Exception) {
      Log.e(TAG, "Error finalizing the recording on service destroy: ${e.message}", e)
    }
  }

  override fun show(options: Map<String, Any?>?): Notification {
    initializeNotification()
    if (options !== state.appliedOptions) {
      state.appliedOptions = options
      applyOptions(options)
    }
    return buildNotification(context)
  }

  /**
   * Rebuilds with an updated paused flag, leaving the sticky RN options untouched.
   */
  fun rebuildWithPausedState(paused: Boolean): Notification {
    state.paused = paused
    return buildNotification(context)
  }

  private fun buildNotification(context: Context): Notification {
    val builder =
      NotificationCompat
        .Builder(context, channelId)
        .setOngoing(!state.dismissible)
        .setOnlyAlertOnce(true)
        .setVisibility(NotificationCompat.VISIBILITY_PUBLIC)
        .setContentTitle(state.title)
        .setContentText(state.contentText)
        .setSmallIcon(
          state.smallIconResourceName?.let(context::drawableResourceId) ?: android.R.drawable.ic_btn_speak_now,
        )

    state.largeIconResourceName?.let(context::drawableResourceId)?.let {
      builder.setLargeIcon(Icon.createWithResource(context, it))
    }
    state.backgroundColor?.let { builder.setColor(it) }

    setupContentIntent(context, builder)
    setupActions(context, builder)
    setupDeleteIntent(context, builder)
    setupChronometer(builder)

    return builder.build()
  }

  private fun setupContentIntent(
    context: Context,
    builder: NotificationCompat.Builder,
  ) {
    val launchIntent = context.packageManager.getLaunchIntentForPackage(context.packageName) ?: return
    state.deepLinkUri?.let {
      launchIntent.action = Intent.ACTION_VIEW
      launchIntent.removeCategory(Intent.CATEGORY_LAUNCHER)
      launchIntent.data = Uri.parse(it)
    }
    builder.setContentIntent(
      PendingIntent.getActivity(
        context,
        REQUEST_CODE_CONTENT,
        launchIntent,
        PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
      ),
    )
  }

  private fun setupActions(
    context: Context,
    builder: NotificationCompat.Builder,
  ) {
    if (state.paused) {
      builder.addAction(
        createAction(
          context,
          RecordingNotificationReceiver.ACTION_RESUME,
          REQUEST_CODE_RESUME,
          state.resumeActionTitle ?: "Resume",
        ),
      )
    } else {
      builder.addAction(
        createAction(
          context,
          RecordingNotificationReceiver.ACTION_PAUSE,
          REQUEST_CODE_PAUSE,
          state.pauseActionTitle ?: "Pause",
        ),
      )
    }

    if (state.showStopAction) {
      builder.addAction(
        createAction(
          context,
          RecordingNotificationReceiver.ACTION_STOP,
          REQUEST_CODE_STOP,
          state.stopActionTitle ?: "Stop",
        ),
      )
    }
  }

  private fun setupDeleteIntent(
    context: Context,
    builder: NotificationCompat.Builder,
  ) {
    val dismissed =
      Intent(RecordingNotificationReceiver.ACTION_DISMISSED)
        .putExtra(RecordingNotificationReceiver.EXTRA_DISMISS_STOPS_RECORDING, state.dismissible)
    builder.setDeleteIntent(createBroadcast(context, dismissed, REQUEST_CODE_DISMISSED))
  }

  private fun createAction(
    context: Context,
    action: String,
    requestCode: Int,
    title: String,
  ): NotificationCompat.Action = NotificationCompat.Action(null, title, createBroadcast(context, Intent(action), requestCode))

  private fun createBroadcast(
    context: Context,
    intent: Intent,
    requestCode: Int,
  ): PendingIntent =
    PendingIntent.getBroadcast(
      context,
      requestCode,
      intent.apply { `package` = context.packageName },
      PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
    )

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

  private fun applyOptions(options: Map<String, Any?>?) {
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

  private fun Map<String, Any?>?.stringOr(
    key: String,
    fallback: String?,
  ): String? = if (this != null && key in this) this[key] as String? else fallback

  private fun Map<String, Any?>?.boolOr(
    key: String,
    fallback: Boolean,
  ): Boolean = if (this != null && key in this) this[key] as Boolean else fallback

  private fun Map<String, Any?>?.intOr(
    key: String,
    fallback: Int?,
  ): Int? = if (this != null && key in this) (this[key] as Number).toInt() else fallback

  private fun createNotificationChannel(context: Context) {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
      val channel =
        NotificationChannel(
          channelId,
          "Recording Audio",
          NotificationManager.IMPORTANCE_LOW,
        ).apply {
          description = "Notifications for ongoing audio recordings"
          lockscreenVisibility = Notification.VISIBILITY_PUBLIC
        }
      val notificationManager =
        context.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
      notificationManager.createNotificationChannel(channel)
    }
    Log.d(TAG, "Notification channel created: $channelId")
  }

  override fun hide() {
    try {
      state.receiver?.let {
        context.unregisterReceiver(it)
        state.receiver = null
      }
      val notificationManager = context.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
      notificationManager.cancel(notificationId)
    } finally {
      state.initialized = false
      state.appliedOptions = null
      state.title = null
      state.contentText = null
      state.smallIconResourceName = null
      state.largeIconResourceName = null
      state.backgroundColor = null
      state.showStopAction = false
      state.dismissible = false
      state.pauseActionTitle = null
      state.resumeActionTitle = null
      state.stopActionTitle = null
      state.deepLinkUri = null
      state.usesChronometer = false
      state.nativePauseControl = true
      state.startedAtMs = null
      state.pausedAtMs = null
      state.paused = false
    }
  }

  override fun getNotificationId(): Int = notificationId

  override fun getChannelId(): String = channelId
}
