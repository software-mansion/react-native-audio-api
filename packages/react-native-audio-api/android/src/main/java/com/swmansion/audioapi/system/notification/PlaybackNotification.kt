package com.swmansion.audioapi.system.notification

import android.app.Notification
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import android.support.v4.media.MediaMetadataCompat
import android.support.v4.media.session.MediaSessionCompat
import android.support.v4.media.session.PlaybackStateCompat
import android.view.KeyEvent
import androidx.core.app.NotificationCompat
import androidx.core.net.toUri
import androidx.media.app.NotificationCompat.MediaStyle
import com.facebook.react.bridge.ReadableMap
import com.facebook.react.bridge.ReadableType
import com.facebook.react.views.imagehelper.ResourceDrawableIdHelper
import com.swmansion.audioapi.R
import com.swmansion.audioapi.system.AudioEvent
import com.swmansion.audioapi.system.AudioEventEmitter
import java.io.File

/**
 * PlaybackNotification
 *
 * This notification:
 * - Shows media metadata (title, artist, album, artwork)
 * - Supports playback controls (play, pause, next, previous, skip)
 * - Integrates with Android MediaSession for lock screen controls
 * - Is persistent and cannot be swiped away when playing
 * - Notifies its dismissal via PlaybackNotificationReceiver
 *
 * Every mutable field below is confined to the React NativeModules queue thread.
 * Artwork arrives asynchronously and is therefore delivered back onto the
 * same queue rather than onto the JS or main thread.
 */
class PlaybackNotification(
  private val context: Context,
  private val emitter: AudioEventEmitter,
  private val artworkLoader: ArtworkLoader,
  private val notificationRedisplay: NotificationRedisplay,
) : BaseNotification {
  override val notificationId = ID

  companion object {
    const val MEDIA_BUTTON = "playback_notification_media_button"
    const val ID = 100
    private const val CHANNEL_ID = "audio_playback"

    /** The skip buttons the session publishes as custom actions, with the interval drawn in. */
    private const val CUSTOM_ACTION_SKIP_FORWARD = "SkipForward"
    private const val CUSTOM_ACTION_SKIP_BACKWARD = "SkipBackward"

    // Must match kDefaultSkipIntervalSeconds on iOS.
    const val DEFAULT_SKIP_INTERVAL_SECONDS = 15
    private const val ARTWORK_TARGET_SIZE_PX = 512
  }

  /**
   * Every control JS can enable, by its JS name. [icon] is drawn on the notification's own button,
   * which only Android 12 and below show; from Android 13 the system draws its own glyphs for these
   * actions, so the mapping is dead once minSdk reaches 33.
   */
  private enum class PlaybackControl(
    val jsName: String,
    val label: String,
    val action: Long,
    val icon: Int,
  ) {
    PLAY("play", "Play", PlaybackStateCompat.ACTION_PLAY, android.R.drawable.ic_media_play),
    PAUSE("pause", "Pause", PlaybackStateCompat.ACTION_PAUSE, android.R.drawable.ic_media_pause),
    STOP("stop", "Stop", PlaybackStateCompat.ACTION_STOP, R.drawable.stop),
    NEXT_TRACK("nextTrack", "Next track", PlaybackStateCompat.ACTION_SKIP_TO_NEXT, android.R.drawable.ic_media_next),
    PREVIOUS_TRACK("previousTrack", "Previous track", PlaybackStateCompat.ACTION_SKIP_TO_PREVIOUS, android.R.drawable.ic_media_previous),
    SKIP_FORWARD("skipForward", "Skip Forward", PlaybackStateCompat.ACTION_FAST_FORWARD, android.R.drawable.ic_media_ff),
    SKIP_BACKWARD("skipBackward", "Skip Backward", PlaybackStateCompat.ACTION_REWIND, android.R.drawable.ic_media_rew),

    /** A session capability (the lock screen's seek bar), never a button. */
    SEEK_TO("seekTo", "Seek", PlaybackStateCompat.ACTION_SEEK_TO, 0),
  }

  private var skipIntervalSeconds: Int = DEFAULT_SKIP_INTERVAL_SECONDS

  private var mediaSession: MediaSessionCompat? = null
  private var notificationBuilder: NotificationCompat.Builder? = null
  private var pb: PlaybackStateCompat.Builder = PlaybackStateCompat.Builder()
  private var controls: Long = 0

  private var isPlaying: Boolean = false

  // Metadata
  private var title: String? = null
  private var artist: String? = null
  private var album: String? = null
  private var artwork: Bitmap? = null
  private var duration: Long = 0L
  private var elapsedTime: Long = 0L
  private var speed: Float = 1.0F
  private var playbackStateVal: Int = PlaybackStateCompat.STATE_PAUSED

  private var artworkRequest: ArtworkLoader.Handle? = null

  /** The artwork currently shown or in flight; the key that de-duplicates repeated updates. */
  private var displayedArtworkUri: Uri? = null

  /**
   * Incremented by every new artwork request and by [hide].
   *
   * A load captures the generation it started with and its result is dropped if that no longer matches.
   */
  private var artworkGeneration: Long = 0

  private fun initializeIfNeeded() {
    if (mediaSession != null) return

    NotificationChannels.create(
      context,
      CHANNEL_ID,
      name = "Media Playback",
      description = "Media playback controls",
      showBadge = false,
    )

    mediaSession =
      MediaSessionCompat(context, "PlaybackNotification").apply {
        setCallback(
          object : MediaSessionCompat.Callback() {
            override fun onPlay() {
              emitter.emit(AudioEvent.PLAYBACK_NOTIFICATION_PLAY)
            }

            override fun onPause() {
              emitter.emit(AudioEvent.PLAYBACK_NOTIFICATION_PAUSE)
            }

            override fun onStop() {
              emitter.emit(AudioEvent.PLAYBACK_NOTIFICATION_STOP)
            }

            override fun onSkipToNext() {
              emitter.emit(AudioEvent.PLAYBACK_NOTIFICATION_NEXT_TRACK)
            }

            override fun onSkipToPrevious() {
              emitter.emit(AudioEvent.PLAYBACK_NOTIFICATION_PREVIOUS_TRACK)
            }

            override fun onFastForward() {
              emitter.emit(AudioEvent.PLAYBACK_NOTIFICATION_SKIP_FORWARD, mapOf("value" to skipIntervalSeconds))
            }

            override fun onRewind() {
              emitter.emit(AudioEvent.PLAYBACK_NOTIFICATION_SKIP_BACKWARD, mapOf("value" to skipIntervalSeconds))
            }

            override fun onSeekTo(pos: Long) {
              emitter.emit(AudioEvent.PLAYBACK_NOTIFICATION_SEEK_TO, mapOf("value" to pos / 1000.0))
            }

            override fun onCustomAction(
              action: String?,
              extras: android.os.Bundle?,
            ) {
              when (action) {
                CUSTOM_ACTION_SKIP_FORWARD -> onFastForward()
                CUSTOM_ACTION_SKIP_BACKWARD -> onRewind()
              }
            }
          },
        )
        isActive = true
      }

    notificationBuilder =
      NotificationCompat
        .Builder(context, CHANNEL_ID)
        .setSmallIcon(android.R.drawable.ic_media_play)
        .setVisibility(NotificationCompat.VISIBILITY_PUBLIC)
        .setPriority(NotificationCompat.PRIORITY_HIGH)

    NotificationIntents.launchApp(context, requestCode = 0)?.let { notificationBuilder?.setContentIntent(it) }
    notificationBuilder?.setDeleteIntent(
      NotificationIntents.broadcast(context, Intent(PlaybackNotificationReceiver.ACTION_NOTIFICATION_DISMISSED), notificationId),
    )

    pb.setActions(controls)
  }

  override fun show(options: ReadableMap?): Notification {
    initializeIfNeeded()
    if (options != null) {
      updateInternal(options)
    }
    return checkNotNull(notificationBuilder).build()
  }

  override fun hide() {
    if (mediaSession == null) return

    // Invalidates any load already on its way back to this queue; see artworkGeneration.
    artworkGeneration++
    artworkRequest?.cancel()
    artworkRequest = null
    displayedArtworkUri = null

    mediaSession?.isActive = false
    mediaSession?.release()
    mediaSession = null
    notificationBuilder = null

    controls = 0
    pb = PlaybackStateCompat.Builder()
    isPlaying = false
    artwork = null
  }

  /** @return whether the interval changed. JS sends it with every update. */
  private fun applySkipInterval(info: ReadableMap): Boolean {
    if (!info.hasKey("skipInterval")) return false
    val interval = info.getDouble("skipInterval").toInt()
    if (interval == skipIntervalSeconds) return false
    skipIntervalSeconds = interval
    return true
  }

  private fun updateInternal(info: ReadableMap) {
    if (applySkipInterval(info)) {
      // Only rebuild the skip icons here. Publishing the playback state now would show the
      // previous position before this update's elapsedTime is read below.
      updatePlaybackActionState()
    }

    if (info.hasKey("control") && info.hasKey("enabled")) {
      enableControl(info.getString("control"), info.getBoolean("enabled"))
      return
    }

    if (info.hasKey("title")) title = info.getString("title")
    if (info.hasKey("artist")) artist = info.getString("artist")
    if (info.hasKey("album")) album = info.getString("album")
    if (info.hasKey("duration")) duration = (info.getDouble("duration") * 1000).toLong()

    if (info.hasKey("androidSmallIcon")) {
      val smallIcon = resolveSmallIconResource(info)
      if (smallIcon != 0) {
        notificationBuilder?.setSmallIcon(smallIcon)
      }
    }

    if (info.hasKey("artwork")) {
      val artworkUri = resolveArtworkUri(info)
      if (artworkUri != null && artworkUri != displayedArtworkUri) {
        artworkRequest?.cancel()
        displayedArtworkUri = artworkUri

        val generation = ++artworkGeneration
        artworkRequest =
          artworkLoader.load(artworkUri, ARTWORK_TARGET_SIZE_PX) { bitmap ->
            onArtworkLoaded(generation, bitmap)
          }
      }
    }

    if (info.hasKey("speed")) {
      speed = info.getDouble("speed").toFloat()
    }

    if (isPlaying && speed == 0F) {
      speed = 1F
    }

    if (info.hasKey("elapsedTime")) {
      elapsedTime = (info.getDouble("elapsedTime") * 1000).toLong()
    }

    if (info.hasKey("state")) {
      when (info.getString("state")) {
        "playing", "state_playing" -> playbackStateVal = PlaybackStateCompat.STATE_PLAYING
        "paused", "state_paused" -> playbackStateVal = PlaybackStateCompat.STATE_PAUSED
      }
    }

    updatePlaybackState(playbackStateVal)

    publishMetadata()
    // Android 10 and below render the notification's own text, not the session metadata.
    notificationBuilder?.setContentTitle(title)?.setContentText(artist)

    updateNotificationsActions()
  }

  private fun publishMetadata() {
    val session = mediaSession ?: return

    session.setMetadata(
      MediaMetadataCompat
        .Builder()
        .putString(MediaMetadataCompat.METADATA_KEY_TITLE, title)
        .putString(MediaMetadataCompat.METADATA_KEY_ARTIST, artist)
        .putString(MediaMetadataCompat.METADATA_KEY_ALBUM, album)
        .putLong(MediaMetadataCompat.METADATA_KEY_DURATION, duration)
        .apply { artwork?.let { putBitmap(MediaMetadataCompat.METADATA_KEY_ART, it) } }
        .build(),
    )
  }

  private fun onArtworkLoaded(
    generation: Long,
    bitmap: Bitmap?,
  ) {
    if (generation != artworkGeneration) return
    artworkRequest = null

    if (bitmap == null) {
      // Clearing the key lets the same artwork be retried after a transient failure.
      displayedArtworkUri = null
      return
    }

    artwork = bitmap

    val builder = notificationBuilder ?: return
    builder.setLargeIcon(bitmap)
    publishMetadata()
    notificationRedisplay.redisplay(builder.build())
  }

  private fun enableControl(
    name: String?,
    enabled: Boolean,
  ) {
    val control = PlaybackControl.entries.firstOrNull { it.jsName == name } ?: return
    controls = if (enabled) controls or control.action else controls and control.action.inv()

    updatePlaybackActionState()
    updateNotificationsActions()
  }

  private fun updatePlaybackActionState() {
    // The bundled icons show the number 15, so they fit only the default interval.
    val isDefaultInterval = skipIntervalSeconds == DEFAULT_SKIP_INTERVAL_SECONDS
    pb =
      PlaybackStateCompat.Builder().setActions(controls).apply {
        if (hasControl(PlaybackStateCompat.ACTION_REWIND)) {
          val icon = if (isDefaultInterval) R.drawable.skip_backward_15 else R.drawable.skip_backward
          addCustomAction(CUSTOM_ACTION_SKIP_BACKWARD, "Skip Backward", icon)
        }
        if (hasControl(PlaybackStateCompat.ACTION_FAST_FORWARD)) {
          val icon = if (isDefaultInterval) R.drawable.skip_forward_15 else R.drawable.skip_forward
          addCustomAction(CUSTOM_ACTION_SKIP_FORWARD, "Skip Forward", icon)
        }
      }
  }

  private fun updatePlaybackState(playbackStateCode: Int) {
    isPlaying = playbackStateCode == PlaybackStateCompat.STATE_PLAYING

    pb.setState(playbackStateCode, elapsedTime, speed)
    mediaSession?.setPlaybackState(pb.build())

    notificationBuilder?.setOngoing(isPlaying)
  }

  private fun updateNotificationsActions() {
    notificationBuilder?.clearActions()

    val style = MediaStyle()
    style.setMediaSession(mediaSession?.sessionToken)

    var actionCount = 0

    fun addActionIfEnabled(control: PlaybackControl): Int? {
      if (!hasControl(control.action)) return null
      notificationBuilder?.addAction(createAction(control))
      return actionCount++
    }

    val previousTrack = addActionIfEnabled(PlaybackControl.PREVIOUS_TRACK)
    val skipBackward = addActionIfEnabled(PlaybackControl.SKIP_BACKWARD)
    val playbackToggle =
      if (isPlaying) {
        addActionIfEnabled(PlaybackControl.PAUSE) ?: addActionIfEnabled(PlaybackControl.STOP)
      } else {
        addActionIfEnabled(PlaybackControl.PLAY)
      }
    val skipForward = addActionIfEnabled(PlaybackControl.SKIP_FORWARD)
    val nextTrack = addActionIfEnabled(PlaybackControl.NEXT_TRACK)

    // The collapsed notification fits three actions; track changes take precedence over skips.
    style.setShowActionsInCompactView(
      *listOfNotNull(previousTrack ?: skipBackward, playbackToggle, nextTrack ?: skipForward).toIntArray(),
    )

    notificationBuilder?.setStyle(style)
  }

  private fun createAction(control: PlaybackControl): NotificationCompat.Action {
    val pendingIntent =
      if (control == PlaybackControl.SKIP_FORWARD || control == PlaybackControl.SKIP_BACKWARD) {
        val isForward = control == PlaybackControl.SKIP_FORWARD
        val intent =
          Intent(if (isForward) PlaybackNotificationReceiver.ACTION_SKIP_FORWARD else PlaybackNotificationReceiver.ACTION_SKIP_BACKWARD)
            .putExtra(PlaybackNotificationReceiver.EXTRA_SKIP_INTERVAL_SECONDS, skipIntervalSeconds)
        NotificationIntents.broadcast(context, intent, if (isForward) 1001 else 1002)
      } else {
        val keyCode = PlaybackStateCompat.toKeyCode(control.action)
        val intent = Intent(MEDIA_BUTTON).putExtra(Intent.EXTRA_KEY_EVENT, KeyEvent(KeyEvent.ACTION_DOWN, keyCode))
        NotificationIntents.broadcast(context, intent, keyCode)
      }
    return NotificationCompat.Action(control.icon, control.label, pendingIntent)
  }

  private fun hasControl(control: Long): Boolean = (controls and control) == control

  /** The string under [key], or the `uri` of the map there, which is how JS passes a bundled asset. */
  private fun ReadableMap.uriOrString(key: String): String? =
    if (getType(key) == ReadableType.Map) getMap(key)?.getString("uri") else getString(key)

  private fun resolveSmallIconResource(info: ReadableMap): Int {
    val name = info.uriOrString("androidSmallIcon")
    if (name.isNullOrEmpty()) return 0

    return ResourceDrawableIdHelper
      .getResourceDrawableId(context, name)
  }

  private fun resolveArtworkUri(info: ReadableMap): Uri? {
    val isBundledAsset = info.getType("artwork") == ReadableType.Map
    val source = info.uriOrString("artwork")
    if (source.isNullOrEmpty()) return null

    if (isBundledAsset && !source.startsWith("http")) {
      // Yields Uri.EMPTY, never null, when the drawable cannot be resolved.
      val drawableUri =
        ResourceDrawableIdHelper
          .getResourceDrawableUri(context, source)
      if (drawableUri != Uri.EMPTY) return drawableUri
    }

    return if (source.startsWith("/")) Uri.fromFile(File(source)) else source.toUri()
  }
}
