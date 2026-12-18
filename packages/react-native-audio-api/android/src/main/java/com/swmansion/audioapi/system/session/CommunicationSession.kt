package com.swmansion.audioapi.system.session

import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import com.swmansion.audioapi.system.AudioAPIError
import com.swmansion.audioapi.system.CommunicationRoute
import com.swmansion.audioapi.system.RouteChangeReason

/**
 * Android's voice-communication audio session: transient voice-communication focus,
 * `MODE_IN_COMMUNICATION`, and the requested communication device, which it asks of
 * [communicationRoute]: a recording on a Bluetooth headset mic takes precedence over it. Every
 * method runs on the main thread.
 *
 * Methods that need Android 12 (API 31) refuse or no-op below it, so callers need no version
 * checks. A refusal is thrown as an [AudioAPIError].
 */
class CommunicationSession(
  private val audioManager: AudioManager,
  private val audioFocusListener: AudioFocusListener,
  private val communicationRoute: CommunicationRoute,
  private val onRouteChange: (RouteChangeReason) -> Unit,
) {
  private var mode: AndroidAudioMode? = null

  /** A failure holds why the device JS asked for was refused; reported by [activate]. */
  private var preferredDevice: Result<CommunicationDevice>? = null
  private var previousAudioMode: Int? = null

  var isActive = false
    private set

  fun configure(
    mode: AndroidAudioMode?,
    preferredDevice: Result<CommunicationDevice>?,
  ) {
    this.mode = mode
    this.preferredDevice = preferredDevice
  }

  /** A no-op without `inCommunication` mode and when the session is already active. */
  fun activate() {
    if (mode != AndroidAudioMode.IN_COMMUNICATION || isActive) {
      return
    }
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
      throw AudioAPIError.communicationSessionUnsupported()
    }

    previousAudioMode = audioManager.mode
    if (!audioFocusListener.requestCommunicationAudioFocus()) {
      previousAudioMode = null
      throw AudioAPIError.communicationFocusDenied()
    }

    try {
      audioManager.mode = AudioManager.MODE_IN_COMMUNICATION
      preferredDevice?.let { requestDevice(it.getOrThrow()) }
      isActive = true
    } catch (error: Exception) {
      deactivate()
      throw AudioAPIError.communicationSessionActivationFailed(error)
    }
  }

  /** Releases focus, mode, and the device request; safe to call when nothing is held. */
  fun deactivate() {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
      return
    }
    val ownsSession = isActive || previousAudioMode != null

    isActive = false
    // Android keeps a requested communication device until it is cleared or the process dies,
    // with or without a communication session.
    communicationRoute.requestForSession(null)
    if (ownsSession) {
      audioFocusListener.abandonCommunicationAudioFocus()
      previousAudioMode?.let { audioManager.mode = it }
      previousAudioMode = null
    }
  }

  /**
   * While a recording holds a Bluetooth headset's route the request is kept and applied once the
   * recording ends.
   */
  fun requestDevice(device: CommunicationDevice) {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
      throw AudioAPIError.communicationRoutingUnsupported()
    }
    val deviceType = device.deviceType
    if (deviceType == null) {
      communicationRoute.requestForSession(null)
      return
    }

    val target =
      audioManager.availableCommunicationDevices.firstOrNull { it.type == deviceType }
        ?: throw AudioAPIError.communicationDeviceUnavailable(device.jsName)

    if (!communicationRoute.requestForSession(target)) {
      throw AudioAPIError.communicationDeviceRejected(device.jsName)
    }
  }

  fun currentDevice(): AudioDeviceInfo? {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
      return null
    }
    return audioManager.communicationDevice
  }

  /** Reported to JS as an `Override` route change while the session is active. */
  fun onCommunicationDeviceChanged() {
    if (isActive) {
      onRouteChange(RouteChangeReason.OVERRIDE)
    }
  }
}
