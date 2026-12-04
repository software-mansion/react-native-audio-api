package com.swmansion.audioapi.system.session

import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import com.swmansion.audioapi.system.CommunicationRoute

/**
 * Android's voice-communication audio session: transient voice-communication focus,
 * `MODE_IN_COMMUNICATION`, and the requested communication device, which it asks of
 * [communicationRoute]: a recording on a Bluetooth headset mic takes precedence over it. Every
 * method runs on the main thread.
 *
 * Methods that need Android 12 (API 31) refuse or no-op below it, so callers need no version checks.
 */
class CommunicationSession(
  private val audioManager: AudioManager,
  private val audioFocusListener: AudioFocusListener,
  private val communicationRoute: CommunicationRoute,
  private val onRouteChange: (String) -> Unit,
) {
  private var mode: String? = null
  private var preferredDevice: String? = null
  private var previousAudioMode: Int? = null

  var isActive = false
    private set

  fun configure(
    mode: String?,
    preferredDevice: String?,
  ) {
    this.mode = mode?.takeIf { it.isNotEmpty() }
    this.preferredDevice = preferredDevice?.takeIf { it.isNotEmpty() }
  }

  /**
   * Null on success, otherwise why Android refused. A no-op without `inCommunication` mode
   * and when the session is already active.
   */
  fun activate(): String? {
    if (mode != "inCommunication" || isActive) {
      return null
    }
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
      return "Android communication sessions require Android 12 (API 31) or later"
    }

    previousAudioMode = audioManager.mode
    if (!audioFocusListener.requestCommunicationAudioFocus()) {
      previousAudioMode = null
      return "Android denied voice-communication audio focus"
    }

    return try {
      audioManager.mode = AudioManager.MODE_IN_COMMUNICATION
      preferredDevice?.let { device ->
        requestDevice(device)?.let { error -> throw IllegalStateException(error) }
      }
      isActive = true
      null
    } catch (error: Exception) {
      deactivate()
      error.message ?: "Could not activate Android communication audio session"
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
   * Null on success, otherwise why Android refused the route. While a recording holds a Bluetooth
   * headset's route the request is kept and applied once the recording ends.
   */
  fun requestDevice(device: String): String? {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
      return "Android communication devices require Android 12 (API 31) or later"
    }
    if (device == "systemDefault") {
      communicationRoute.requestForSession(null)
      return null
    }

    val deviceType =
      when (device) {
        "speaker" -> AudioDeviceInfo.TYPE_BUILTIN_SPEAKER
        "earpiece" -> AudioDeviceInfo.TYPE_BUILTIN_EARPIECE
        else -> return "Unsupported communication device: $device"
      }
    val target =
      audioManager.availableCommunicationDevices.firstOrNull { it.type == deviceType }
        ?: return "Requested communication device is unavailable: $device"

    if (!communicationRoute.requestForSession(target)) {
      return "Android rejected requested communication device: $device"
    }
    return null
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
      onRouteChange("Override")
    }
  }
}
