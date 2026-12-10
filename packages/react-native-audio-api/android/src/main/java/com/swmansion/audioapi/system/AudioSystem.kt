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
import com.swmansion.audioapi.system.routing.AudioRouting
import com.swmansion.audioapi.system.session.AndroidAudioMode
import com.swmansion.audioapi.system.session.AudioFocusType
import com.swmansion.audioapi.system.session.AudioSession
import com.swmansion.audioapi.system.session.CommunicationDevice
import com.swmansion.audioapi.utils.awaitAnswer
import com.swmansion.audioapi.utils.completeWithError

/**
 * The library's Android system integration, one per process like the app's audio state: the
 * native `AudioSystem` (`AndroidAudioSystem.h`) [attach]es each runtime with the application
 * context and the [ArtworkLoader] its host passes, and calls its methods while that runtime is
 * the current one; the native `AudioClients` call [cleanup] when it no longer is, after the
 * recording stopped. The runtime's components are built over what exists once per process
 * ([AudioRouting]'s parts, released with them, [ForegroundServiceManager], the recorder); their events reach the current
 * runtime's JS through [AudioEventEmitter].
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

  /** Hands an event to the current runtime's registry; dropped while none is attached. */
  @JvmStatic
  external fun broadcastEvent(
    eventOrdinal: Int,
    eventBody: Map<String, Any>,
  )

  /** The current runtime's; null while none is attached. */
  @Volatile
  private var components: RuntimeComponents? = null

  private val current: RuntimeComponents
    get() = checkNotNull(components) { "No runtime is attached" }

  @JvmStatic
  fun attach(
    applicationContext: Context,
    artworkLoader: ArtworkLoader,
  ) {
    components = RuntimeComponents(applicationContext, artworkLoader)
  }

  /** Releases the runtime's components and [AudioRouting]'s parts. */
  @JvmStatic
  fun cleanup() {
    components?.release()
    components = null
  }

  @JvmStatic
  fun devicePreferredSampleRate(): Double = current.session.preferredSampleRate()

  @JvmStatic
  fun systemVolume(): Double = current.session.systemVolume()

  @JvmStatic
  fun setAudioSessionActivity(enabled: Boolean) =
    awaitAnswer<Unit> { answer ->
      current.session.setActivity(enabled) { error -> answer.completeWithError(error) }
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
    current.session.setSystemOptions(AndroidAudioMode.fromJs(mode), device)
  }

  @JvmStatic
  fun observeAudioInterruptions(
    focusType: String,
    enabled: Boolean,
  ) = current.session.observeInterruptions(AudioFocusType.fromJs(focusType), enabled)

  @JvmStatic
  fun observeVolumeChanges(enabled: Boolean) = current.session.observeVolumeChanges(enabled)

  @JvmStatic
  @RequiresApi(Build.VERSION_CODES.O)
  fun getDevicesInfo(): AudioDevicesDescription {
    val devices = current.routing.devicesInfo()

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
    val inputRouter = current.routing.inputRouter
    val device = deviceId?.let { inputRouter.findInputDevice(it) }
    require(deviceId == null || device != null) { "Input device with id $deviceId not found" }
    check(inputRouter.setPreferredInputDevice(device)) {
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
      current.session.setCommunicationDevice(communicationDevice) { error -> answer.completeWithError(error) }
    }
  }

  /** @return null when no communication device is set. */
  @JvmStatic
  @RequiresApi(Build.VERSION_CODES.O)
  fun getCommunicationDevice(): AudioDeviceDescription? =
    awaitAnswer { answer ->
      current.session.getCommunicationDevice { device -> answer.complete(device?.let(::AudioDeviceDescription)) }
    }

  @JvmStatic
  @RequiresPermission(Manifest.permission.POST_NOTIFICATIONS)
  fun showNotification(
    type: String,
    key: String,
    options: Map<String, Any?>,
  ) {
    check(type != "recording" || !BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) { RECORDING_DISABLED_MESSAGE }
    onNotificationThread { notifications -> notifications.show(type, key, options) }
  }

  @JvmStatic
  fun hideNotification(key: String) = onNotificationThread { notifications -> notifications.hide(key) }

  @JvmStatic
  fun isNotificationActive(key: String): Boolean = onNotificationThread { notifications -> notifications.isActive(key) }

  private fun <T> onNotificationThread(action: (AudioNotifications) -> T): T {
    val notifications = current.notifications
    return awaitAnswer(NOTIFICATION_THREAD_TIMEOUT_MS) { answer ->
      notifications.post {
        runCatching { action(notifications) }.fold(answer::complete, answer::completeExceptionally)
      }
    }
  }
}

/** What one runtime builds over [AudioRouting]'s parts, from [attach][AudioSystem.attach] to [cleanup][AudioSystem.cleanup]. */
private class RuntimeComponents(
  context: Context,
  artworkLoader: ArtworkLoader,
) {
  val notifications: AudioNotifications
  val session: AudioSession
  val routing: AudioRouting.Parts

  /** Every lifetime subscription of the components; [release] unregisters them all. */
  private val subscriptions = mutableListOf<SystemSubscription>()

  init {
    val audioManager = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    val mainHandler = Handler(Looper.getMainLooper())

    NativeFileInfo.initialize(context)
    routing = AudioRouting.parts(context)
    notifications = AudioNotifications(context, AudioEventEmitter, artworkLoader)
    session = AudioSession(audioManager, AudioEventEmitter, mainHandler, context, routing.communicationRoute)
    AudioRouting.onCommunicationDeviceChanged = session::onCommunicationDeviceChanged

    notifications.subscriptions.forEach { subscription ->
      subscription.register()
      subscriptions += subscription
    }
  }

  fun release() {
    AudioRouting.onCommunicationDeviceChanged = null
    notifications.release()
    session.release()
    AudioRouting.release()

    subscriptions.forEach(SystemSubscription::unregister)
    subscriptions.clear()
  }
}
