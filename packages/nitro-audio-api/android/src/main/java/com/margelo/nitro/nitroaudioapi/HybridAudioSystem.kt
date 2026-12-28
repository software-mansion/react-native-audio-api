package com.margelo.nitro.nitroaudioapi

import android.annotation.SuppressLint
import com.margelo.nitro.core.Promise
import com.swmansion.audioapi.BuildConfig
import com.swmansion.audioapi.system.AudioAPIError
import com.swmansion.audioapi.system.AudioPermissions
import com.swmansion.audioapi.system.AudioSystem
import com.swmansion.audioapi.system.PermissionStatus
import com.swmansion.audioapi.system.routing.AudioDeviceDescription
import android.media.AudioDeviceInfo as AndroidAudioDeviceInfo

/** Adapts the library to Nitro: [AudioSystem] does the work, this converts arguments and settles promises. */
class HybridAudioSystem : HybridAudioSystemSpec() {
  companion object : HybridAudioSystemSpec.Companion {
    override fun constructor() = HybridAudioSystem()

    /** A promise of [toJs] of what [call] reports. `registerModule.ts` reads the code back from the message. */
    private fun <T, R> promise(
      toJs: (T) -> R,
      call: (onResult: (Result<T>) -> Unit) -> Unit,
    ): Promise<R> {
      val promise = Promise<R>()
      call { result ->
        result.fold(
          onSuccess = { promise.resolve(toJs(it)) },
          onFailure = { error ->
            val code = (error as? AudioAPIError)?.code ?: AudioAPIError.UNKNOWN_CODE
            promise.reject(RuntimeException("<$code>${error.message}</$code>", error))
          },
        )
      }
      return promise
    }

    private fun promise(call: (onResult: (Result<Unit>) -> Unit) -> Unit): Promise<Unit> = promise({}, call)

    private fun AndroidAudioDeviceInfo.toJs() = AudioDeviceDescription(this).let { AudioDeviceInfo(it.id, it.name, it.category) }

    private fun List<AndroidAudioDeviceInfo>.toJs() = map { it.toJs() }.toTypedArray()
  }

  private val permissions =
    AudioPermissions(NitroAudioAPIHost.applicationContext) { NitroAudioAPIHost.currentActivity }

  override fun getDevicePreferredSampleRate(): Double = AudioSystem.devicePreferredSampleRate()

  override fun isFfmpegEnabled(): Boolean = BuildConfig.RN_AUDIO_API_FFMPEG_ENABLED

  override fun setAudioSessionActivity(enabled: Boolean) = promise { AudioSystem.setSessionActivity(enabled, it) }

  /** The iOS options are AVAudioSession settings and have no Android counterpart. */
  override fun setSystemOptions(
    ios: IOSSessionOptions,
    android: AndroidSessionOptions,
  ) = AudioSystem.setSystemOptions(android.mode, android.communicationDevice)

  /** Android has no session to hand over to the app. */
  override fun disableSessionManagement() = Unit

  override fun observeAudioInterruptions(
    focusType: String,
    enabled: Boolean,
  ) = AudioSystem.observeAudioInterruptions(focusType, enabled)

  override fun observeRecordingInterruptions(enabled: Boolean) = AudioSystem.observeRecordingInterruptions(enabled)

  override fun isRecordingInterrupted(): Boolean = AudioSystem.isRecordingInterrupted()

  /** iOS only: Android gives focus back to the app by itself. */
  override fun activelyReclaimSession(enabled: Boolean) = Unit

  override fun observeVolumeChanges(enabled: Boolean) = AudioSystem.observeVolumeChanges(enabled)

  override fun getSystemVolume(): Double = AudioSystem.systemVolume()

  override fun requestRecordingPermissions() = promise(PermissionStatus::jsName, permissions::requestRecording)

  override fun checkRecordingPermissions() = promise(PermissionStatus::jsName) { it(runCatching(permissions::checkRecording)) }

  override fun requestNotificationPermissions() = promise(PermissionStatus::jsName, permissions::requestNotifications)

  override fun checkNotificationPermissions() = promise(PermissionStatus::jsName) { it(runCatching(permissions::checkNotifications)) }

  override fun getDevicesInfo() =
    promise({ devices ->
      AudioDevicesInfo(
        availableInputs = devices.availableInputs.toJs(),
        availableOutputs = devices.availableOutputs.toJs(),
        currentInputs = devices.currentInputs.toJs(),
        currentOutputs = emptyArray(),
      )
    }) { it(runCatching(AudioSystem::devicesInfo)) }

  override fun setInputDevice(deviceId: String?) = promise { AudioSystem.setInputDevice(deviceId, it) }

  override fun setCommunicationDevice(device: String) = promise { AudioSystem.setCommunicationDevice(device, it) }

  override fun getCommunicationDevice() = promise({ device -> device?.toJs() }, AudioSystem::getCommunicationDevice)

  @SuppressLint("MissingPermission") // The app declares and requests it; without it nothing shows.
  override fun showNotification(
    type: String,
    key: String,
    options: Map<String, Variant_Boolean_String_Double>,
  ) = promise { onResult ->
    onResult(
      runCatching {
        AudioSystem.showNotification(type, key, options.mapValues { (_, option) -> option.match({ it }, { it }, { it }) })
      },
    )
  }

  override fun hideNotification(key: String) = promise { it(runCatching { AudioSystem.hideNotification(key) }) }
}
