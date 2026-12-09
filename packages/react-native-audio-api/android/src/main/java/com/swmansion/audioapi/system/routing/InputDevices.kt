package com.swmansion.audioapi.system.routing

import android.media.AudioDeviceInfo
import android.media.AudioManager

/** The connected inputs a recording can capture from. Holds no state of its own. */
class InputDevices(
  private val audioManager: AudioManager,
) {
  /** Connected inputs a recording can open, without the ones reserved for the system. */
  fun recordable(): List<AudioDeviceInfo> =
    audioManager
      .getDevices(AudioManager.GET_DEVICES_INPUTS)
      .filter { it.type !in SYSTEM_ONLY_INPUT_TYPES }

  fun find(deviceId: Int): AudioDeviceInfo? = recordable().firstOrNull { it.id == deviceId }

  /** The connected external mic to capture from when nothing is selected, if any. */
  fun automatic(): AudioDeviceInfo? = preferredAutomaticInput(recordable())

  companion object {
    private val SYSTEM_ONLY_INPUT_TYPES =
      setOf(
        AudioDeviceInfo.TYPE_TELEPHONY,
        AudioDeviceInfo.TYPE_REMOTE_SUBMIX,
        AudioDeviceInfo.TYPE_FM_TUNER,
        AudioDeviceInfo.TYPE_TV_TUNER,
      )

    /**
     * External mics a recording uses when nothing is selected, most preferred first. A
     * dedicated USB mic or interface is the clearest sign of intent; a Bluetooth headset
     * comes last because its mic is call quality and costs the headset its playback quality.
     */
    private val AUTOMATIC_INPUT_TYPES =
      listOf(
        AudioDeviceInfo.TYPE_USB_DEVICE,
        AudioDeviceInfo.TYPE_USB_HEADSET,
        AudioDeviceInfo.TYPE_WIRED_HEADSET,
        AudioDeviceInfo.TYPE_BLUETOOTH_SCO,
      )

    fun isAutomaticInputCandidate(device: AudioDeviceInfo): Boolean = device.isSource && device.type in AUTOMATIC_INPUT_TYPES

    /** The most preferred external mic among [inputs], by [AUTOMATIC_INPUT_TYPES] order. */
    fun preferredAutomaticInput(inputs: List<AudioDeviceInfo>): AudioDeviceInfo? =
      AUTOMATIC_INPUT_TYPES.firstNotNullOfOrNull { type -> inputs.firstOrNull { it.type == type } }
  }
}
