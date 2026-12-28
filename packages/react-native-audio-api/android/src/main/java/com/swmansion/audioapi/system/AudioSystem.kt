package com.swmansion.audioapi.system

import android.Manifest
import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import androidx.annotation.RequiresPermission
import com.swmansion.audioapi.BuildConfig
import com.swmansion.audioapi.system.notification.ArtworkLoader
import com.swmansion.audioapi.system.notification.AudioNotifications
import com.swmansion.audioapi.system.routing.AudioRouteEvents
import com.swmansion.audioapi.system.routing.AudioRouting
import com.swmansion.audioapi.system.session.AndroidAudioMode
import com.swmansion.audioapi.system.session.AudioFocusType
import com.swmansion.audioapi.system.session.AudioSession
import com.swmansion.audioapi.system.session.CommunicationDevice
import java.util.concurrent.Executors

/**
 * The library's Android system integration, the one entry point a host module calls. Process-wide:
 * the components live from [initialize] to [cleanup], which the host runs one at a time. The other
 * methods take JS's names and may be called from any thread unless they say otherwise. What they
 * refuse they report as an [AudioAPIError], thrown or handed to the callback.
 *
 * Permissions are not here: they need the host's current activity and work before [initialize], so
 * the host owns an [AudioPermissions].
 */
object AudioSystem {
  private val mainHandler = Handler(Looper.getMainLooper())

  /** Runs [setInputDevice]'s selections one at a time, in the order JS made them. */
  private val inputSelectionExecutor = Executors.newSingleThreadExecutor()

  /** Everything [initialize] builds, published in one write and released together. */
  private class Components(
    val notifications: AudioNotifications,
    val session: AudioSession,
    val routing: AudioRouting,
    /** Shared by the session and routing; see [CommunicationRoute]. */
    val communicationRoute: CommunicationRoute,
    /** Every lifetime subscription of the components; [cleanup] unregisters them all. */
    val subscriptions: List<SystemSubscription>,
  )

  /**
   * Null before [initialize] and again after [cleanup]. Android can start the foreground service
   * and the notification receivers outside that window, so every caller handles null. Any thread.
   */
  @Volatile
  private var components: Components? = null

  /** For the foreground service and the notification receivers; a host calls [showNotification]. */
  internal val notifications: AudioNotifications? get() = components?.notifications

  /** For the native recorder, through [NativeInputRouting]. */
  internal val routing: AudioRouting? get() = components?.routing

  /**
   * Runs [cleanup] first when the previous install never did: a second React host, or a host
   * without a teardown hook.
   *
   * [applicationContext] is held for the process's lifetime. [artworkLoader] comes from the host,
   * which may already have an image pipeline and its caches to share.
   */
  fun initialize(
    eventDispatcher: AudioEventDispatcher,
    applicationContext: Context,
    artworkLoader: ArtworkLoader,
  ) {
    cleanup()

    val audioManager = applicationContext.getSystemService(Context.AUDIO_SERVICE) as AudioManager

    NativeFileInfo.initialize(applicationContext)
    val communicationRoute = CommunicationRoute(audioManager)
    val notifications = AudioNotifications(applicationContext, eventDispatcher, artworkLoader)
    val session = AudioSession(audioManager, eventDispatcher, mainHandler, applicationContext, communicationRoute)
    val routing = AudioRouting(audioManager, applicationContext, eventDispatcher, communicationRoute)
    val routeEvents = AudioRouteEvents(audioManager, applicationContext, mainHandler, RouteEventDispatch(routing, session))
    val subscriptions = notifications.subscriptions + routeEvents

    components = Components(notifications, session, routing, communicationRoute, subscriptions)
    // Last: route events reach the routing and the session as soon as they are registered.
    subscriptions.forEach(SystemSubscription::register)
  }

  /** Stops the recording and releases every component. */
  fun cleanup() {
    val released = components ?: return
    // While the components are still published: the recording gives its input route back through
    // [routing], and needs the foreground service until it ends.
    NativeRecorderControl.stop()
    // Before the releases: late callers find nothing rather than a component being released.
    components = null

    released.notifications.release()
    released.session.release()
    released.subscriptions.forEach(SystemSubscription::unregister)
    released.routing.release()

    // Last: the recording's teardown above can hand the route back to a session request that the
    // session's own release, posted to the main thread, has not withdrawn yet.
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      released.communicationRoute.release()
    }
  }

  // Session

  fun devicePreferredSampleRate(): Double = initialized().session.preferredSampleRate()

  /** See [AudioSession.systemVolume]. */
  fun systemVolume(): Double = initialized().session.systemVolume()

  /** Calls [onComplete] on the main thread, or in place when not initialized. */
  fun setSessionActivity(
    active: Boolean,
    onComplete: (Result<Unit>) -> Unit,
  ) {
    val session = components?.session ?: return onComplete(Result.failure(AudioAPIError.notInitialized()))
    session.setActivity(active, onComplete)
  }

  /** An unknown [communicationDevice] is reported by the next activation, the first to use it. */
  fun setSystemOptions(
    mode: String?,
    communicationDevice: String?,
  ) {
    val device = communicationDevice?.takeIf { it.isNotEmpty() }?.let { runCatching { CommunicationDevice.fromJs(it) } }
    components?.session?.setSystemOptions(AndroidAudioMode.fromJs(mode), device)
  }

  fun observeAudioInterruptions(
    focusType: String?,
    enabled: Boolean,
  ) {
    components?.session?.observeInterruptions(AudioFocusType.fromJs(focusType), enabled)
  }

  /** See [AudioSession.observeRecordingInterruptions]. */
  fun observeRecordingInterruptions(enabled: Boolean) {
    components?.session?.observeRecordingInterruptions(enabled)
  }

  fun isRecordingInterrupted(): Boolean = NativeRecorderControl.isRecordingInterrupted()

  fun observeVolumeChanges(enabled: Boolean) {
    components?.session?.observeVolumeChanges(enabled)
  }

  // Routing

  fun devicesInfo(): AudioRouting.DevicesInfo = initialized().routing.devicesInfo()

  /**
   * A null [deviceId] lets the system choose. Calls [onComplete] on a background thread once a
   * running recording has moved to the new input, or in place when not initialized.
   */
  fun setInputDevice(
    deviceId: String?,
    onComplete: (Result<Unit>) -> Unit,
  ) {
    val routing = components?.routing ?: return onComplete(Result.failure(AudioAPIError.notInitialized()))
    inputSelectionExecutor.execute {
      onComplete(
        runCatching {
          // A call queued before a cleanup must not move a recording the next install started.
          if (components?.routing !== routing) {
            throw AudioAPIError.notInitialized()
          }
          val device = deviceId?.let { routing.findInputDevice(it) ?: throw AudioAPIError.inputDeviceNotFound(it) }
          if (!routing.setPreferredInputDevice(device)) {
            throw AudioAPIError.preferredInputRejected()
          }
        },
      )
    }
  }

  /** Calls [onComplete] on the main thread, or in place when [name] is refused up front. */
  fun setCommunicationDevice(
    name: String?,
    onComplete: (Result<Unit>) -> Unit,
  ) {
    val (device, session) =
      runCatching {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) throw AudioAPIError.communicationRoutingUnsupported()
        CommunicationDevice.fromJs(name ?: throw AudioAPIError.communicationDeviceMissing()) to initialized().session
      }.getOrElse { return onComplete(Result.failure(it)) }
    session.setCommunicationDevice(device, onComplete)
  }

  /** Null when none is set. Calls [onResult] on the main thread, or in place when not initialized. */
  fun getCommunicationDevice(onResult: (Result<AudioDeviceInfo?>) -> Unit) {
    val session = components?.session ?: return onResult(Result.failure(AudioAPIError.notInitialized()))
    session.getCommunicationDevice { device -> onResult(Result.success(device)) }
  }

  // Notifications

  /**
   * See [AudioNotifications.show]. Call this and [hideNotification] on one thread, the one the
   * [ArtworkLoader] delivers on: a notification's state is confined to it.
   */
  @Suppress("SimplifyBooleanWithConstants")
  @RequiresPermission(Manifest.permission.POST_NOTIFICATIONS)
  fun showNotification(
    type: String?,
    key: String?,
    options: Map<String, Any?>?,
  ) {
    if (type == null || key == null) {
      throw AudioAPIError.notificationTypeOrKeyMissing()
    }
    // BuildConfig flags are constants of this build, but each app build sets them its own way.
    if (type == "recording" && BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) {
      throw AudioAPIError.recordingDisabled()
    }
    val notifications = initialized().notifications
    try {
      notifications.show(type, key, options)
    } catch (exception: Exception) {
      throw AudioAPIError.notificationShowFailed(exception)
    }
  }

  fun hideNotification(key: String?) {
    if (key == null) {
      throw AudioAPIError.notificationKeyMissing()
    }
    initialized().notifications.hide(key)
  }

  private fun initialized(): Components = components ?: throw AudioAPIError.notInitialized()
}
