package com.swmansion.audioapi.system.session

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import com.swmansion.audioapi.system.AudioEvent
import com.swmansion.audioapi.system.AudioEventEmitter

/** Sends the JS `volumeChange` event with [volume] on every system volume change. */
class VolumeChangeListener(
  private val emitter: AudioEventEmitter,
  private val volume: () -> Double,
) : BroadcastReceiver() {
  override fun onReceive(
    context: Context?,
    intent: Intent?,
  ) {
    emitter.emit(AudioEvent.VOLUME_CHANGE, mapOf("value" to volume()))
  }

  fun getIntentFilter(): IntentFilter = IntentFilter("android.media.VOLUME_CHANGED_ACTION")
}
