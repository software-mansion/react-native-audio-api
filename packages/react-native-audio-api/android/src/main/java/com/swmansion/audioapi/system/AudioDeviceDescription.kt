package com.swmansion.audioapi.system

import android.media.AudioDeviceInfo
import android.os.Build
import androidx.annotation.RequiresApi

/** The `AudioDeviceInfo` shape JS receives; `AndroidAudioSystem.cpp` reads its fields. */
class AudioDeviceDescription(
  @JvmField val id: String,
  @JvmField val name: String,
  @JvmField val category: String,
) {
  @RequiresApi(Build.VERSION_CODES.O)
  constructor(device: AudioDeviceInfo) : this(device.id.toString(), name(device), category(device))

  private companion object {
    fun name(device: AudioDeviceInfo): String =
      // Built-in mics share one product name and differ only by address (bottom, back, top), which
      // Android reports from 9 (API 28).
      if (device.type == AudioDeviceInfo.TYPE_BUILTIN_MIC &&
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.P &&
        device.address.isNotEmpty()
      ) {
        "${device.productName} (${device.address})"
      } else {
        device.productName.toString()
      }

    fun category(device: AudioDeviceInfo): String =
      when (device.type) {
        AudioDeviceInfo.TYPE_BUILTIN_MIC -> "Built-in Mic"
        AudioDeviceInfo.TYPE_BUILTIN_EARPIECE -> "Built-in Earpiece"
        AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> "Built-in Speaker"
        AudioDeviceInfo.TYPE_WIRED_HEADSET -> "Wired Headset"
        AudioDeviceInfo.TYPE_WIRED_HEADPHONES -> "Wired Headphones"
        AudioDeviceInfo.TYPE_BLUETOOTH_A2DP -> "Bluetooth A2DP"
        AudioDeviceInfo.TYPE_BLUETOOTH_SCO -> "Bluetooth SCO"
        AudioDeviceInfo.TYPE_BLE_HEADSET -> "Bluetooth LE Headset"
        AudioDeviceInfo.TYPE_BLE_SPEAKER -> "Bluetooth LE Speaker"
        AudioDeviceInfo.TYPE_USB_DEVICE -> "USB Device"
        AudioDeviceInfo.TYPE_USB_HEADSET -> "USB Headset"
        AudioDeviceInfo.TYPE_USB_ACCESSORY -> "USB Accessory"
        else -> "Other (${device.type})"
      }
  }
}

/** `getDevicesInfo()`'s answer; Android does not say which output is in use, so JS gets no current outputs. */
class AudioDevicesDescription(
  @JvmField val currentInputs: Array<AudioDeviceDescription>,
  @JvmField val availableInputs: Array<AudioDeviceDescription>,
  @JvmField val availableOutputs: Array<AudioDeviceDescription>,
)
