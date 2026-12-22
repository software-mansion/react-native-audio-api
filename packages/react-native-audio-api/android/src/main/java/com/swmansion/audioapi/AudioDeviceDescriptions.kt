package com.swmansion.audioapi

import android.media.AudioDeviceInfo
import android.os.Build
import androidx.annotation.RequiresApi
import com.facebook.react.bridge.Arguments
import com.facebook.react.bridge.WritableArray
import com.facebook.react.bridge.WritableMap

/** The `AudioDeviceInfo` shape JS receives: `id`, `name` and `category`. */
@RequiresApi(Build.VERSION_CODES.O)
object AudioDeviceDescriptions {
  fun describe(device: AudioDeviceInfo): WritableMap =
    Arguments.createMap().apply {
      putString("id", device.id.toString())
      putString("name", name(device))
      putString("category", category(device))
    }

  fun describeAll(devices: Iterable<AudioDeviceInfo>): WritableArray =
    Arguments.createArray().also { array -> devices.forEach { array.pushMap(describe(it)) } }

  private fun name(device: AudioDeviceInfo): String =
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

  private fun category(device: AudioDeviceInfo): String =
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
