package com.swmansion.audioapi.system

import android.media.AudioDeviceInfo
import com.swmansion.audioapi.system.routing.AudioRouteEvents
import com.swmansion.audioapi.system.session.AudioSession

/**
 * Decides which of one runtime's components hear each system route event, on the main thread. The
 * process's input router follows the same events itself, see
 * [com.swmansion.audioapi.system.routing.AudioRouting].
 */
class RouteEventDispatch(
  private val emitter: AudioEventEmitter,
  private val session: AudioSession,
) : AudioRouteEvents.Listener {
  override fun onDevicesAdded(devices: Array<out AudioDeviceInfo>) = emitter.emitRouteChange(RouteChangeReason.NEW_DEVICE_AVAILABLE)

  override fun onDevicesRemoved(devices: Array<out AudioDeviceInfo>) = emitter.emitRouteChange(RouteChangeReason.OLD_DEVICE_UNAVAILABLE)

  override fun onCommunicationDeviceChanged(device: AudioDeviceInfo?) = session.onCommunicationDeviceChanged()

  override fun onScoAudioStateChanged(connected: Boolean) = Unit
}
