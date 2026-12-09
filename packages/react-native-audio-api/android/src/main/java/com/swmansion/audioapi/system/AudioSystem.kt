package com.swmansion.audioapi.system

import android.Manifest
import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import androidx.annotation.RequiresApi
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
import com.swmansion.audioapi.utils.awaitAnswer
import com.swmansion.audioapi.utils.completeWithError

/**
 * The process-wide owner of the library's Android system components (Android's audio resources are
 * per process). The host's Kotlin side calls [initialize] before installing the library; the native
 * `AudioSystem` (`AndroidAudioSystem.h`) calls the `@JvmStatic` methods and, at teardown, [cleanup].
 *
 * Its methods take JS's names and shapes and are called on native threads, never on the main
 * thread: each returns once done and reports a failure by throwing.
 */
object AudioSystem {
  internal const val RECORDING_DISABLED_MESSAGE =
    "Recording is unavailable: react-native-audio-api was built with \"disableAudioRecorder\": true."

  /**
   * [AudioNotifications.post] drops its action once React Native tears down the queue it runs on,
   * with no way to tell, so a wait for the notification thread gives up after this long.
   */
  private const val NOTIFICATION_THREAD_TIMEOUT_MS = 10_000L

  private val mainHandler = Handler(Looper.getMainLooper())

  private var isInitialized = false

  /** Shared by the session and routing; see [CommunicationRoute]. */
  private lateinit var communicationRoute: CommunicationRoute

  /** Every lifetime subscription of the components; [cleanup] unregisters them all. */
  private val subscriptions = mutableListOf<SystemSubscription>()

  lateinit var notifications: AudioNotifications
    private set
  lateinit var session: AudioSession
    private set
  lateinit var routing: AudioRouting
    private set

  /** For what Android can start before [initialize]: the foreground service and the receivers. */
  val notificationsIfReady: AudioNotifications?
    get() = if (::notifications.isInitialized) notifications else null

  /** Builds the components, first cleaning up what an earlier call left. */
  @Synchronized
  fun initialize(
    applicationContext: Context,
    artworkLoader: ArtworkLoader,
  ) {
    cleanup()

    val context = applicationContext
    val audioManager = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    val emitter = AudioEventEmitter()

    NativeFileInfo.initialize(context)
    communicationRoute = CommunicationRoute(audioManager)
    notifications = AudioNotifications(context, emitter, artworkLoader)
    session = AudioSession(audioManager, emitter, mainHandler, context, communicationRoute)
    routing = AudioRouting(audioManager, context, emitter, communicationRoute)
    val routeEvents = AudioRouteEvents(audioManager, context, mainHandler, RouteEventDispatch(routing, session))
    isInitialized = true

    // Last: route events reach the routing and the session as soon as they are registered.
    (notifications.subscriptions + routeEvents).forEach { subscription ->
      subscription.register()
      subscriptions += subscription
    }
  }

  /** Called by the native `AudioSystem`'s `invalidate()` while it is the live instance. Idempotent. */
  @JvmStatic
  @Synchronized
  fun cleanup() {
    if (!isInitialized) return
    isInitialized = false

    // Before the cleanup below pulls the foreground service and input routing from under it.
    NativeRecorderControl.stop()

    notifications.release()
    session.release()

    subscriptions.forEach(SystemSubscription::unregister)
    subscriptions.clear()

    routing.release()

    // Last: the recording's teardown above can hand the route back to a session request that the
    // session's own release, posted to the main thread, has not withdrawn yet.
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      communicationRoute.release()
    }
  }

  /** Hands an event to the live native `AudioSystem`'s registry; dropped while there is none. */
  @JvmStatic
  external fun broadcastEvent(
    eventOrdinal: Int,
    eventBody: Map<String, Any>,
  )

  @JvmStatic
  fun devicePreferredSampleRate(): Double = session.preferredSampleRate()

  @JvmStatic
  fun systemVolume(): Double = session.systemVolume()

  @JvmStatic
  fun setAudioSessionActivity(enabled: Boolean) =
    awaitAnswer<Unit> { answer ->
      session.setActivity(enabled) { error -> answer.completeWithError(error) }
    }

  @JvmStatic
  fun setSystemOptions(
    mode: String?,
    communicationDevice: String?,
  ) {
    val device =
      communicationDevice?.takeIf { it.isNotEmpty() }?.let { name ->
        CommunicationDevice.fromJs(name)?.let { Result.success(it) }
          ?: Result.failure(IllegalArgumentException(CommunicationDevice.unsupportedMessage(name)))
      }
    session.setSystemOptions(AndroidAudioMode.fromJs(mode), device)
  }

  @JvmStatic
  fun observeAudioInterruptions(
    focusType: String,
    enabled: Boolean,
  ) = session.observeInterruptions(AudioFocusType.fromJs(focusType), enabled)

  @JvmStatic
  fun observeVolumeChanges(enabled: Boolean) = session.observeVolumeChanges(enabled)

  @RequiresApi(Build.VERSION_CODES.O)
  @JvmStatic
  fun getDevicesInfo(): AudioDevicesDescription {
    val devices = routing.devicesInfo()

    fun describe(devices: List<AudioDeviceInfo>) = devices.map(::AudioDeviceDescription).toTypedArray()

    return AudioDevicesDescription(
      currentInputs = describe(devices.currentInputs),
      availableInputs = describe(devices.availableInputs),
      availableOutputs = describe(devices.availableOutputs),
    )
  }

  /** May block while a running recording moves to the new input. */
  @JvmStatic
  fun setInputDevice(deviceId: String?) {
    val device = deviceId?.let { routing.findInputDevice(it) }
    require(deviceId == null || device != null) { "Input device with id $deviceId not found" }
    check(routing.setPreferredInputDevice(device)) {
      "The running recording could not continue on the selected input device."
    }
  }

  @JvmStatic
  fun setCommunicationDevice(device: String) {
    check(Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      "Communication-device routing requires Android 12 (API 31) or later"
    }
    val communicationDevice =
      requireNotNull(CommunicationDevice.fromJs(device)) { CommunicationDevice.unsupportedMessage(device) }

    awaitAnswer<Unit> { answer ->
      session.setCommunicationDevice(communicationDevice) { error -> answer.completeWithError(error) }
    }
  }

  /** @return null when no communication device is set. */
  @RequiresApi(Build.VERSION_CODES.O)
  @JvmStatic
  fun getCommunicationDevice(): AudioDeviceDescription? =
    awaitAnswer { answer ->
      session.getCommunicationDevice { device -> answer.complete(device?.let(::AudioDeviceDescription)) }
    }

  @RequiresPermission(Manifest.permission.POST_NOTIFICATIONS)
  @JvmStatic
  fun showNotification(
    type: String,
    key: String,
    options: Map<String, Any?>,
  ) {
    check(type != "recording" || !BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) { RECORDING_DISABLED_MESSAGE }
    onNotificationThread { notifications.show(type, key, options) }
  }

  @JvmStatic
  fun hideNotification(key: String) = onNotificationThread { notifications.hide(key) }

  @JvmStatic
  fun isNotificationActive(key: String): Boolean = onNotificationThread { notifications.isActive(key) }

  private fun <T> onNotificationThread(action: () -> T): T =
    awaitAnswer(NOTIFICATION_THREAD_TIMEOUT_MS) { answer ->
      notifications.post {
        runCatching(action).fold(answer::complete, answer::completeExceptionally)
      }
    }
}
