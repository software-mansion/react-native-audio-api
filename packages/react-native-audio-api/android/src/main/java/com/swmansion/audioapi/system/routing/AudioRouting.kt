package com.swmansion.audioapi.system.routing

import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import com.swmansion.audioapi.system.AudioEventDispatcher
import com.swmansion.audioapi.system.CommunicationRoute
import com.swmansion.audioapi.system.RouteChangeReason

/**
 * The audio route: which input a recording captures from, and how it follows the system route
 * events [com.swmansion.audioapi.system.RouteEventDispatch] hands it, on the main thread.
 */
class AudioRouting(
  private val audioManager: AudioManager,
  context: Context,
  private val eventDispatcher: AudioEventDispatcher,
  communicationRoute: CommunicationRoute,
) {
  private val inputDevices = InputDevices(audioManager)

  private val inputRouter =
    AudioInputRouter(inputDevices, BluetoothScoLink(audioManager, context, communicationRoute), eventDispatcher::broadcastRouteChange)

  fun findInputDevice(deviceId: String): AudioDeviceInfo? = inputRouter.findInputDevice(deviceId)

  /** See [AudioInputRouter.setPreferredInputDevice]. */
  fun setPreferredInputDevice(device: AudioDeviceInfo?): Boolean = inputRouter.setPreferredInputDevice(device)

  /** See [AudioInputRouter.acquireInputRoute]: blocks, and must be balanced by [releaseInputRoute]. */
  fun acquireInputRoute(): AudioInputRouter.InputRoute = inputRouter.acquireInputRoute()

  fun captureStreamOpened(deviceId: Int?) = inputRouter.captureStreamOpened(deviceId)

  fun releaseInputRoute() = inputRouter.releaseInputRoute()

  /** The devices `getDevicesInfo()` reports; Android does not say which output is in use. */
  class DevicesInfo(
    val currentInputs: List<AudioDeviceInfo>,
    val availableInputs: List<AudioDeviceInfo>,
    val availableOutputs: List<AudioDeviceInfo>,
  )

  fun devicesInfo(): DevicesInfo {
    val inputs = inputDevices.recordable()
    val currentInputDeviceId = inputRouter.currentInputDeviceId

    return DevicesInfo(
      currentInputs = inputs.filter { it.id == currentInputDeviceId },
      availableInputs = inputs,
      availableOutputs = audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS).toList(),
    )
  }

  /** Tears down routing still up, for when the module goes away mid-recording. */
  fun release() = inputRouter.cleanup()

  fun onDevicesAdded(devices: Array<out AudioDeviceInfo>) {
    inputRouter.followAddedInputDevices(devices)
    eventDispatcher.broadcastRouteChange(RouteChangeReason.NEW_DEVICE_AVAILABLE)
  }

  fun onDevicesRemoved(devices: Array<out AudioDeviceInfo>) {
    inputRouter.forgetPreferredInputDeviceIfRemoved(devices)
    eventDispatcher.broadcastRouteChange(RouteChangeReason.OLD_DEVICE_UNAVAILABLE)
  }

  fun onCommunicationDeviceChanged(device: AudioDeviceInfo?) {
    inputRouter.onCommunicationRouteChanged(scoRouted = device?.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO)
  }

  fun onScoAudioStateChanged(connected: Boolean) = inputRouter.onCommunicationRouteChanged(scoRouted = connected)
}
