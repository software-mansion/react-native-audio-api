package com.swmansion.audioapi.system

import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.util.Log
import androidx.annotation.RequiresApi
import com.swmansion.audioapi.LogTag

/**
 * The only writer of the process's communication device (Android 12+). Two callers ask for one:
 * the communication session (speaker or earpiece) and a recording on a Bluetooth headset mic
 * (the headset's SCO device, without which the mic delivers no frames).
 *
 * The recording wins: while it holds its request the session's request is kept but not applied,
 * and it is applied again once the recording withdraws. The device is cleared only when neither
 * holds a request. Called from the main thread (session) and recorder threads (capture).
 */
class CommunicationRoute(
  private val audioManager: AudioManager,
) {
  private var sessionDevice: AudioDeviceInfo? = null
  private var captureDevice: AudioDeviceInfo? = null

  /**
   * [device] null withdraws the session's request. While a recording holds the route this only
   * records the request and returns true; it is applied when the recording withdraws. A repeated
   * request is applied again, so a route another app took is asked for again.
   *
   * @return false when Android rejected [device]; the previous request stays.
   */
  @RequiresApi(Build.VERSION_CODES.S)
  @Synchronized
  fun requestForSession(device: AudioDeviceInfo?): Boolean {
    if (device == null && sessionDevice == null) {
      return true
    }
    if (captureDevice != null) {
      sessionDevice = device
      return true
    }

    if (device == null) {
      audioManager.clearCommunicationDevice()
    } else if (!audioManager.setCommunicationDevice(device)) {
      return false
    }
    sessionDevice = device
    return true
  }

  /**
   * Routes communication to [device] for a recording, over any session request. Applied even
   * when already held, so a link the platform dropped is requested again.
   */
  @RequiresApi(Build.VERSION_CODES.S)
  @Synchronized
  fun requestForCapture(device: AudioDeviceInfo): Boolean {
    if (!audioManager.setCommunicationDevice(device)) {
      return false
    }
    captureDevice = device
    return true
  }

  /** Hands the route back to the session's request, or clears it when there is none. */
  @RequiresApi(Build.VERSION_CODES.S)
  @Synchronized
  fun withdrawCapture() {
    if (captureDevice == null) {
      return
    }
    captureDevice = null
    applySessionRequest()
  }

  /** Drops both requests, for when the module goes away. */
  @RequiresApi(Build.VERSION_CODES.S)
  @Synchronized
  fun release() {
    if (sessionDevice == null && captureDevice == null) {
      return
    }
    sessionDevice = null
    captureDevice = null
    audioManager.clearCommunicationDevice()
  }

  @RequiresApi(Build.VERSION_CODES.S)
  private fun applySessionRequest() {
    val device = sessionDevice
    if (device == null) {
      audioManager.clearCommunicationDevice()
      return
    }
    if (!audioManager.setCommunicationDevice(device)) {
      // The device went away during the recording; the platform picks the route instead.
      Log.w(TAG, "Could not restore the session's communication device after the recording")
      sessionDevice = null
      audioManager.clearCommunicationDevice()
    }
  }

  private companion object {
    const val TAG = LogTag.PREFIX + "CommunicationRoute"
  }
}
