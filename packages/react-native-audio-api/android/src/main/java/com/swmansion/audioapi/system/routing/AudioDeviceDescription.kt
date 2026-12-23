package com.swmansion.audioapi.system.routing

import android.media.AudioDeviceInfo
import android.os.Build
import androidx.annotation.RequiresApi

/** What JS's `AudioDeviceInfo` tells about [device]. */
@RequiresApi(Build.VERSION_CODES.O)
class AudioDeviceDescription(
  device: AudioDeviceInfo,
) {
  val id: String = device.id.toString()

  val name: String =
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

  val category: String =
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
