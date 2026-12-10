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
 * The library's Android system integration for one JS runtime, as `IOSAudioSystem` is on iOS: built
 * by that runtime's native `AudioSystem` (`AndroidAudioSystem.h`) from the application context and
 * the [ArtworkLoader] the host passes it, which calls its methods and, at teardown, [cleanup]. It builds the runtime's components over
 * what exists once per process ([AudioRouting], [ForegroundServiceManager], the recorder), and
 * its events reach that runtime's JS through [emitter].
 *
 * Its methods take JS's names and shapes and are called on native threads, never on the main
 * thread: each returns once done and reports a failure by throwing.
 */
class AudioSystem(
  applicationContext: Context,
  artworkLoader: ArtworkLoader,
  /** Names this runtime to the native side, which delivers [emitter]'s events to its JS. */
  runtimeId: Int,
) {
  companion object {
    internal const val RECORDING_DISABLED_MESSAGE =
      "Recording is unavailable: react-native-audio-api was built with \"disableAudioRecorder\": true."

    /**
     * [AudioNotifications.post] drops its action once React Native tears down the queue it runs on,
     * with no way to tell, so a wait for the notification thread gives up after this long.
     */
    private const val NOTIFICATION_THREAD_TIMEOUT_MS = 10_000L

    private val mainHandler = Handler(Looper.getMainLooper())

    /** Hands an event to the registry of the native `AudioSystem` that built the runtime's [AudioSystem]; dropped once it is invalidated. */
    @JvmStatic
    external fun broadcastEvent(
      runtimeId: Int,
      eventOrdinal: Int,
      eventBody: Map<String, Any>,
    )
  }

  private val emitter = AudioEventEmitter(runtimeId)

  /** Every lifetime subscription of the components; [cleanup] unregisters them all. */
  private val subscriptions = mutableListOf<SystemSubscription>()

  private val notifications: AudioNotifications
  private val session: AudioSession
  private val routing: AudioRouting.Parts

  init {
    val context = applicationContext
    val audioManager = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager

    NativeFileInfo.initialize(context)
    routing = AudioRouting.attach(context, emitter)
    notifications = AudioNotifications(context, emitter, artworkLoader)
    session = AudioSession(audioManager, emitter, mainHandler, context, routing.communicationRoute)
    val routeEvents = AudioRouteEvents(audioManager, context, mainHandler, RouteEventDispatch(emitter, session))

    // Last: route events reach the routing and the session as soon as they are registered.
    (notifications.subscriptions + routeEvents).forEach { subscription ->
      subscription.register()
      subscriptions += subscription
    }
  }

  /**
   * Releases this runtime's components and detaches it from [AudioRouting], which the last
   * runtime releases. Called once, by the native `AudioSystem`'s `invalidate()`.
   */
  fun cleanup() {
    notifications.release()
    session.release()

    subscriptions.forEach(SystemSubscription::unregister)
    subscriptions.clear()

    AudioRouting.detach(emitter)
  }

  fun devicePreferredSampleRate(): Double = session.preferredSampleRate()

  fun systemVolume(): Double = session.systemVolume()

  fun setAudioSessionActivity(enabled: Boolean) =
    awaitAnswer<Unit> { answer ->
      session.setActivity(enabled) { error -> answer.completeWithError(error) }
    }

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

  fun observeAudioInterruptions(
    focusType: String,
    enabled: Boolean,
  ) = session.observeInterruptions(AudioFocusType.fromJs(focusType), enabled)

  fun observeVolumeChanges(enabled: Boolean) = session.observeVolumeChanges(enabled)

  @RequiresApi(Build.VERSION_CODES.O)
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
  fun setInputDevice(deviceId: String?) {
    val device = deviceId?.let { routing.inputRouter.findInputDevice(it) }
    require(deviceId == null || device != null) { "Input device with id $deviceId not found" }
    check(routing.inputRouter.setPreferredInputDevice(device)) {
      "The running recording could not continue on the selected input device."
    }
  }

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
  fun getCommunicationDevice(): AudioDeviceDescription? =
    awaitAnswer { answer ->
      session.getCommunicationDevice { device -> answer.complete(device?.let(::AudioDeviceDescription)) }
    }

  @RequiresPermission(Manifest.permission.POST_NOTIFICATIONS)
  fun showNotification(
    type: String,
    key: String,
    options: Map<String, Any?>,
  ) {
    check(type != "recording" || !BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) { RECORDING_DISABLED_MESSAGE }
    onNotificationThread { notifications.show(type, key, options) }
  }

  fun hideNotification(key: String) = onNotificationThread { notifications.hide(key) }

  fun isNotificationActive(key: String): Boolean = onNotificationThread { notifications.isActive(key) }

  private fun <T> onNotificationThread(action: () -> T): T =
    awaitAnswer(NOTIFICATION_THREAD_TIMEOUT_MS) { answer ->
      notifications.post {
        runCatching(action).fold(answer::complete, answer::completeExceptionally)
      }
    }
}
