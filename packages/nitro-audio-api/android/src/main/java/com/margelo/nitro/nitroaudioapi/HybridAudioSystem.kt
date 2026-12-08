package com.margelo.nitro.nitroaudioapi

import android.Manifest
import android.os.Build
import androidx.activity.result.ActivityResultLauncher
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.RequiresApi
import com.margelo.nitro.core.Promise
import com.swmansion.audioapi.system.AudioSystem
import com.swmansion.audioapi.system.routing.AudioDeviceDescription
import com.swmansion.audioapi.system.session.AndroidAudioMode
import com.swmansion.audioapi.system.session.CommunicationDevice
import java.util.concurrent.atomic.AtomicInteger
import android.media.AudioDeviceInfo as AndroidAudioDeviceInfo
import com.margelo.nitroui.runtime.BuildConfig as NitroUIBuildConfig
import com.swmansion.audioapi.system.PermissionStatus as SystemPermissionStatus
import com.swmansion.audioapi.system.session.AudioFocusType as SystemAudioFocusType

/**
 * Android `AudioSystem`: forwards to the same [AudioSystem] components React Native's `AudioAPIModule.kt` uses,
 * converting Nitro's types instead of React Native's.
 */
class HybridAudioSystem : HybridAudioSystemSpec() {
  companion object : HybridAudioSystemSpec.Companion {
    /** Creates an instance for JavaScript's `new AudioSystem()`. */
    override fun constructor() = HybridAudioSystem()

    private const val RECORDING_DISABLED_MESSAGE =
      "Recording is unavailable: nitro-audio-api was built with \"disableAudioRecorder\": true."
    private val permissionRequestCount = AtomicInteger()
  }

  override fun getDevicePreferredSampleRate(): Double = AudioSystem.session.preferredSampleRate()

  override fun isFfmpegEnabled(): Boolean = NitroUIBuildConfig.NITRO_AUDIO_API_FFMPEG_ENABLED

  override fun setAudioSessionActivity(enabled: Boolean): Promise<Unit> {
    val promise = Promise<Unit>()
    AudioSystem.session.setActivity(enabled) { error ->
      if (error == null) promise.resolve(Unit) else promise.reject(IllegalStateException(error))
    }
    return promise
  }

  /** The iOS options are AVAudioSession settings and have no Android counterpart. */
  override fun setSystemOptions(
    ios: IOSSessionOptions,
    android: AndroidSessionOptions,
  ) {
    val communicationDevice =
      android.communicationDevice?.takeIf { it.isNotEmpty() }?.let { name ->
        CommunicationDevice.fromJs(name)?.let { Result.success(it) }
          ?: Result.failure(IllegalArgumentException(CommunicationDevice.unsupportedMessage(name)))
      }
    AudioSystem.session.setSystemOptions(AndroidAudioMode.fromJs(android.mode), communicationDevice)
  }

  override fun disableSessionManagement() {
    // Android has no session for the library to stop managing.
  }

  override fun observeAudioInterruptions(
    focusType: AudioFocusType,
    enabled: Boolean,
  ) {
    val focus =
      when (focusType) {
        AudioFocusType.GAINTRANSIENT -> SystemAudioFocusType.GAIN_TRANSIENT
        AudioFocusType.GAINTRANSIENTMAYDUCK -> SystemAudioFocusType.GAIN_TRANSIENT_MAY_DUCK
        AudioFocusType.GAINTRANSIENTEXCLUSIVE -> SystemAudioFocusType.GAIN_TRANSIENT_EXCLUSIVE
        AudioFocusType.GAIN -> SystemAudioFocusType.GAIN
      }
    AudioSystem.session.observeInterruptions(focus, enabled)
  }

  override fun activelyReclaimSession(enabled: Boolean) {
    // Nothing to do on Android.
  }

  override fun observeVolumeChanges(enabled: Boolean) = AudioSystem.session.observeVolumeChanges(enabled)

  override fun getSystemVolume(): Double = AudioSystem.session.systemVolume()

  override fun requestRecordingPermissions(): Promise<PermissionStatus> {
    if (NitroUIBuildConfig.NITRO_AUDIO_API_RECORDER_DISABLED) {
      return rejected(IllegalStateException(RECORDING_DISABLED_MESSAGE))
    }
    return requestPermission(Manifest.permission.RECORD_AUDIO)
  }

  override fun checkRecordingPermissions(): Promise<PermissionStatus> {
    if (NitroUIBuildConfig.NITRO_AUDIO_API_RECORDER_DISABLED) {
      return rejected(IllegalStateException(RECORDING_DISABLED_MESSAGE))
    }
    return resolved(status(SystemPermissionStatus.ofRecording(applicationContext, NitroAudioAPIInitializer.currentActivity)))
  }

  override fun requestNotificationPermissions(): Promise<PermissionStatus> {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) {
      // Granted by default before Android 13
      return resolved(PermissionStatus.GRANTED)
    }
    return requestPermission(Manifest.permission.POST_NOTIFICATIONS)
  }

  override fun checkNotificationPermissions(): Promise<PermissionStatus> =
    resolved(status(SystemPermissionStatus.ofNotifications(applicationContext, NitroAudioAPIInitializer.currentActivity)))

  @RequiresApi(Build.VERSION_CODES.O)
  override fun getDevicesInfo(): Promise<AudioDevicesInfo> {
    val devices = AudioSystem.routing.devicesInfo()

    fun list(devices: Iterable<AndroidAudioDeviceInfo>) = devices.map(::deviceInfo).toTypedArray()
    return resolved(
      AudioDevicesInfo(
        availableInputs = list(devices.availableInputs),
        availableOutputs = list(devices.availableOutputs),
        currentInputs = list(devices.currentInputs),
        currentOutputs = emptyArray(),
      ),
    )
  }

  override fun setInputDevice(deviceId: String?): Promise<Unit> {
    val device = deviceId?.let { AudioSystem.routing.findInputDevice(it) }
    if (deviceId != null && device == null) {
      return rejected(IllegalArgumentException("Input device with id $deviceId not found"))
    }
    if (!AudioSystem.routing.setPreferredInputDevice(device)) {
      return rejected(IllegalStateException("The running recording could not continue on the selected input device."))
    }
    return resolved(Unit)
  }

  override fun setCommunicationDevice(device: String): Promise<Unit> {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
      return rejected(UnsupportedOperationException("Communication-device routing requires Android 12 (API 31) or later"))
    }
    val communicationDevice =
      CommunicationDevice.fromJs(device)
        ?: return rejected(IllegalArgumentException(CommunicationDevice.unsupportedMessage(device)))
    val promise = Promise<Unit>()
    AudioSystem.session.setCommunicationDevice(communicationDevice) { error ->
      if (error == null) promise.resolve(Unit) else promise.reject(IllegalStateException(error))
    }
    return promise
  }

  @RequiresApi(Build.VERSION_CODES.O)
  override fun getCommunicationDevice(): Promise<AudioDeviceInfo?> {
    val promise = Promise<AudioDeviceInfo?>()
    AudioSystem.session.getCommunicationDevice { device -> promise.resolve(device?.let(::deviceInfo)) }
    return promise
  }

  override fun showNotification(
    type: NotificationType,
    key: String,
    options: Map<String, Variant_Boolean_String_Double>,
  ): Promise<NotificationOpResponse> {
    if (type == NotificationType.RECORDING && NitroUIBuildConfig.NITRO_AUDIO_API_RECORDER_DISABLED) {
      return resolved(NotificationOpResponse(false, RECORDING_DISABLED_MESSAGE))
    }
    return respond {
      AudioSystem.notifications.show(
        type.stringValue,
        key,
        options.mapValues { (_, value) -> value.match({ it }, { it }, { it }) },
      )
    }
  }

  override fun hideNotification(key: String): Promise<NotificationOpResponse> = respond { AudioSystem.notifications.hide(key) }

  override fun isNotificationActive(key: String): Promise<Boolean> =
    resolved(runCatching { AudioSystem.notifications.isActive(key) }.getOrDefault(false))

  private fun respond(action: () -> Unit): Promise<NotificationOpResponse> =
    resolved(
      runCatching(action).fold(
        onSuccess = { NotificationOpResponse(true, null) },
        onFailure = { NotificationOpResponse(false, it.message ?: "Unknown error") },
      ),
    )

  private fun requestPermission(permission: String): Promise<PermissionStatus> {
    val promise = Promise<PermissionStatus>()
    val activity =
      NitroAudioAPIInitializer.currentActivity
        ?: return rejected(IllegalStateException("No activity to request $permission from"))
    activity.runOnUiThread {
      lateinit var launcher: ActivityResultLauncher<String>
      launcher =
        activity.activityResultRegistry.register(
          "nitro-audio-api:permission:${permissionRequestCount.incrementAndGet()}",
          ActivityResultContracts.RequestPermission(),
        ) { isGranted ->
          launcher.unregister()
          promise.resolve(if (isGranted) PermissionStatus.GRANTED else PermissionStatus.DENIED)
        }
      launcher.launch(permission)
    }
    return promise
  }

  private fun <T> resolved(value: T): Promise<T> = Promise<T>().apply { resolve(value) }

  private fun <T> rejected(error: Throwable): Promise<T> = Promise<T>().apply { reject(error) }

  private val applicationContext get() = NitroAudioAPIInitializer.applicationContext

  private fun status(value: SystemPermissionStatus): PermissionStatus =
    when (value) {
      SystemPermissionStatus.GRANTED -> PermissionStatus.GRANTED
      SystemPermissionStatus.DENIED -> PermissionStatus.DENIED
      SystemPermissionStatus.UNDETERMINED -> PermissionStatus.UNDETERMINED
    }

  @RequiresApi(Build.VERSION_CODES.O)
  private fun deviceInfo(device: AndroidAudioDeviceInfo) =
    AudioDeviceDescription.of(device).let { AudioDeviceInfo(id = it.id, name = it.name, category = it.category) }
}
