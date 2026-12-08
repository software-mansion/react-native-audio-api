package com.swmansion.audioapi.system.routing

import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.CommunicationRoute
import com.swmansion.audioapi.system.RouteChangeReason

/**
 * The audio route: which input a recording captures from, and how it follows the system route
 * events [com.swmansion.audioapi.system.RouteEventDispatch] hands it, on the main thread.
 */
class AudioRouting(
  private val audioManager: AudioManager,
  context: Context,
  private val emitter: AudioEventEmitter,
  communicationRoute: CommunicationRoute,
) {
  private val inputDevices = InputDevices(audioManager)

  private val bluetoothScoLink = BluetoothScoLink(audioManager, context, communicationRoute)

  private val inputRouter = AudioInputRouter(inputDevices, bluetoothScoLink, emitter::emitRouteChange)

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

  /** Tears down routing still up and unpins the output, for when the module goes away mid-recording. */
  fun release() = bluetoothScoLink.release()

  fun onDevicesAdded(devices: Array<out AudioDeviceInfo>) {
    inputRouter.followAddedInputDevices(devices)
    clearRestorePinIfOutputsChanged(devices)
    emitter.emitRouteChange(RouteChangeReason.NEW_DEVICE_AVAILABLE)
  }

  fun onDevicesRemoved(devices: Array<out AudioDeviceInfo>) {
    inputRouter.forgetPreferredInputDeviceIfRemoved(devices)
    clearRestorePinIfOutputsChanged(devices)
    emitter.emitRouteChange(RouteChangeReason.OLD_DEVICE_UNAVAILABLE)
  }

  fun onCommunicationDeviceChanged(device: AudioDeviceInfo?) {
    inputRouter.onCommunicationRouteChanged(scoRouted = device?.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO)
  }

  fun onScoAudioStateChanged(connected: Boolean) {
    bluetoothScoLink.onScoAudioStateChanged(connected)
    // 12+ follows the link through the communication device instead.
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
      inputRouter.onCommunicationRouteChanged(scoRouted = connected)
    }
  }

  /** Lets the platform pick the output again once an output device comes or goes. */
  private fun clearRestorePinIfOutputsChanged(devices: Array<out AudioDeviceInfo>) {
    if (devices.any { it.isSink }) {
      bluetoothScoLink.clearRestorePin()
    }
  }
}
