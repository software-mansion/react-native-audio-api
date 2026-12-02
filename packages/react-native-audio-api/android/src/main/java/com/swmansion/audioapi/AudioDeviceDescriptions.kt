package com.swmansion.audioapi

import android.media.AudioDeviceInfo
import android.os.Build
import androidx.annotation.RequiresApi
import com.facebook.react.bridge.Arguments
import com.facebook.react.bridge.WritableArray
import com.facebook.react.bridge.WritableMap
import com.swmansion.audioapi.system.routing.AudioDeviceDescription

/** [AudioDeviceDescription] as React Native's maps. */
@RequiresApi(Build.VERSION_CODES.O)
object AudioDeviceDescriptions {
  fun describe(device: AudioDeviceInfo): WritableMap =
    AudioDeviceDescription.of(device).let { description ->
      Arguments.createMap().apply {
        putString("id", description.id)
        putString("name", description.name)
        putString("category", description.category)
      }
    }

  fun describeAll(devices: Iterable<AudioDeviceInfo>): WritableArray =
    Arguments.createArray().also { array -> devices.forEach { array.pushMap(describe(it)) } }
}
