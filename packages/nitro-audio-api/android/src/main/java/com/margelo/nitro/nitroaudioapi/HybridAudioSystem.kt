package com.margelo.nitro.nitroaudioapi

import android.Manifest
import android.media.AudioManager
import android.os.Build
import androidx.activity.result.ActivityResultLauncher
import androidx.activity.result.contract.ActivityResultContracts
import com.margelo.nitro.core.Promise
import com.swmansion.audioapi.system.MediaSessionManager
import java.util.concurrent.atomic.AtomicInteger
import com.margelo.nitroui.runtime.BuildConfig as NitroUIBuildConfig

/**
 * Android `AudioSystem`: forwards to the same managers React Native's `AudioAPIModule.kt` uses,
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

  override fun getDevicePreferredSampleRate(): Double = MediaSessionManager.getDevicePreferredSampleRate()

  override fun isFfmpegEnabled(): Boolean = NitroUIBuildConfig.NITRO_AUDIO_API_FFMPEG_ENABLED

  override fun setAudioSessionActivity(enabled: Boolean): Promise<Unit> {
    val promise = Promise<Unit>()
    MediaSessionManager.setAudioSessionActivity(enabled) { error ->
      if (error == null) promise.resolve(Unit) else promise.reject(IllegalStateException(error))
    }
    return promise
  }

  /** The iOS options are AVAudioSession settings and have no Android counterpart. */
  override fun setSystemOptions(
    ios: IOSSessionOptions,
    android: AndroidSessionOptions,
  ) = MediaSessionManager.setSystemOptions(android.mode, android.communicationDevice)

  override fun disableSessionManagement() {
    // Android has no session for the library to stop managing.
  }

  override fun observeAudioInterruptions(
    focusType: AudioFocusType,
    enabled: Boolean,
  ) {
    val focus =
      when (focusType) {
        AudioFocusType.GAINTRANSIENT -> AudioManager.AUDIOFOCUS_GAIN_TRANSIENT
        AudioFocusType.GAINTRANSIENTMAYDUCK -> AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK
        AudioFocusType.GAINTRANSIENTEXCLUSIVE -> AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_EXCLUSIVE
        AudioFocusType.GAIN -> AudioManager.AUDIOFOCUS_GAIN
      }
    MediaSessionManager.observeAudioInterruptions(focus, enabled)
  }

  override fun activelyReclaimSession(enabled: Boolean) = MediaSessionManager.activelyReclaimSession(enabled)

  override fun observeVolumeChanges(enabled: Boolean) = MediaSessionManager.observeVolumeChanges(enabled)

  override fun getSystemVolume(): Double = MediaSessionManager.getSystemVolume()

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
    return resolved(status(MediaSessionManager.checkRecordingPermissions(NitroAudioAPIInitializer.currentActivity)))
  }

  override fun requestNotificationPermissions(): Promise<PermissionStatus> {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) {
      // Granted by default before Android 13
      return resolved(PermissionStatus.GRANTED)
    }
    return requestPermission(Manifest.permission.POST_NOTIFICATIONS)
  }

  override fun checkNotificationPermissions(): Promise<PermissionStatus> =
    resolved(status(MediaSessionManager.checkNotificationPermissions(NitroAudioAPIInitializer.currentActivity)))

  override fun getDevicesInfo(): Promise<AudioDevicesInfo> {
    val info = MediaSessionManager.getDevicesInfo()

    fun list(key: String) = info[key].orEmpty().map(::deviceInfo).toTypedArray()
    return resolved(
      AudioDevicesInfo(
        availableInputs = list("availableInputs"),
        availableOutputs = list("availableOutputs"),
        currentInputs = list("currentInputs"),
        currentOutputs = list("currentOutputs"),
      ),
    )
  }

  override fun setInputDevice(deviceId: String?): Promise<Unit> {
    val device = deviceId?.let { MediaSessionManager.inputRouter.findInputDevice(it) }
    if (deviceId != null && device == null) {
      return rejected(IllegalArgumentException("Input device with id $deviceId not found"))
    }
    if (!MediaSessionManager.inputRouter.setPreferredInputDevice(device)) {
      return rejected(IllegalStateException("The running recording could not continue on the selected input device."))
    }
    return resolved(Unit)
  }

  override fun setCommunicationDevice(device: String): Promise<Unit> {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
      return rejected(UnsupportedOperationException("Communication-device routing requires Android 12 (API 31) or later"))
    }
    val promise = Promise<Unit>()
    MediaSessionManager.setCommunicationDevice(device) { error ->
      if (error == null) promise.resolve(Unit) else promise.reject(IllegalStateException(error))
    }
    return promise
  }

  override fun getCommunicationDevice(): Promise<AudioDeviceInfo?> {
    val promise = Promise<AudioDeviceInfo?>()
    MediaSessionManager.getCommunicationDevice { device -> promise.resolve(device?.let(::deviceInfo)) }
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
      MediaSessionManager.showNotification(
        type.stringValue,
        key,
        options.mapValues { (_, value) -> value.match({ it }, { it }, { it }) },
      )
    }
  }

  override fun hideNotification(key: String): Promise<NotificationOpResponse> = respond { MediaSessionManager.hideNotification(key) }

  override fun isNotificationActive(key: String): Promise<Boolean> =
    resolved(runCatching { MediaSessionManager.isNotificationActive(key) }.getOrDefault(false))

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

  private fun status(value: String): PermissionStatus = PermissionStatus.fromString(value) ?: PermissionStatus.UNDETERMINED

  private fun deviceInfo(device: Map<String, String>) =
    AudioDeviceInfo(id = device.getValue("id"), name = device.getValue("name"), category = device.getValue("category"))
}
