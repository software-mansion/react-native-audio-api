package com.swmansion.audioapi.system.session

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import com.swmansion.audioapi.AudioAPIModule
import com.swmansion.audioapi.system.AudioEvent
import java.lang.ref.WeakReference

/** Sends the JS `volumeChange` event with [volume] on every system volume change. */
class VolumeChangeListener(
  private val audioAPIModule: WeakReference<AudioAPIModule>,
  private val volume: () -> Double,
) : BroadcastReceiver() {
  override fun onReceive(
    context: Context?,
    intent: Intent?,
  ) {
    audioAPIModule.get()?.invokeHandlerWithEventNameAndEventBody(
      AudioEvent.VOLUME_CHANGE.ordinal,
      mapOf("value" to volume()),
    )
  }

  fun getIntentFilter(): IntentFilter = IntentFilter("android.media.VOLUME_CHANGED_ACTION")
}
