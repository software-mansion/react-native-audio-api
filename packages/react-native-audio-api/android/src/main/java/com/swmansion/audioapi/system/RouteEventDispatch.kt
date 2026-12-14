package com.swmansion.audioapi.system

import android.media.AudioDeviceInfo
import com.swmansion.audioapi.system.routing.AudioRouteEvents
import com.swmansion.audioapi.system.routing.AudioRouting
import com.swmansion.audioapi.system.session.AudioSession

/** Decides which components hear each system route event. Called on the main thread. */
class RouteEventDispatch(
  private val routing: AudioRouting,
  private val session: AudioSession,
) : AudioRouteEvents.Listener {
  override fun onDevicesAdded(devices: Array<out AudioDeviceInfo>) = routing.onDevicesAdded(devices)

  override fun onDevicesRemoved(devices: Array<out AudioDeviceInfo>) = routing.onDevicesRemoved(devices)

  override fun onCommunicationDeviceChanged(device: AudioDeviceInfo?) {
    routing.onCommunicationDeviceChanged(device)
    session.onCommunicationDeviceChanged()
  }

  override fun onScoAudioStateChanged(connected: Boolean) = routing.onScoAudioStateChanged(connected)
}
