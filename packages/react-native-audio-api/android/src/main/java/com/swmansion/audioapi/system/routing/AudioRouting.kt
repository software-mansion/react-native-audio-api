package com.swmansion.audioapi.system.routing

import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import androidx.annotation.RequiresApi
import com.facebook.react.bridge.Arguments
import com.facebook.react.bridge.ReadableMap
import com.swmansion.audioapi.system.AudioDeviceDescriptions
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

  private val inputRouter =
    AudioInputRouter(inputDevices, BluetoothScoLink(audioManager, context, communicationRoute), emitter::emitRouteChange)

  fun findInputDevice(deviceId: String): AudioDeviceInfo? = inputRouter.findInputDevice(deviceId)

  /** See [AudioInputRouter.setPreferredInputDevice]. */
  fun setPreferredInputDevice(device: AudioDeviceInfo?): Boolean = inputRouter.setPreferredInputDevice(device)

  /** See [AudioInputRouter.acquireInputRoute]: blocks, and must be balanced by [releaseInputRoute]. */
  fun acquireInputRoute(): AudioInputRouter.InputRoute = inputRouter.acquireInputRoute()

  fun captureStreamOpened(deviceId: Int?) = inputRouter.captureStreamOpened(deviceId)

  fun releaseInputRoute() = inputRouter.releaseInputRoute()

  @RequiresApi(Build.VERSION_CODES.O)
  fun devicesInfo(): ReadableMap {
    val inputs = inputDevices.recordable()
    val currentInputDeviceId = inputRouter.currentInputDeviceId
    val outputs = audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS).asIterable()

    return Arguments.createMap().apply {
      putArray("currentInputs", AudioDeviceDescriptions.describeAll(inputs.filter { it.id == currentInputDeviceId }))
      putArray("currentOutputs", Arguments.createArray())
      putArray("availableInputs", AudioDeviceDescriptions.describeAll(inputs))
      putArray("availableOutputs", AudioDeviceDescriptions.describeAll(outputs))
    }
  }

  /** Tears down routing still up, for when the module goes away mid-recording. */
  fun release() = inputRouter.cleanup()

  fun onDevicesAdded(devices: Array<out AudioDeviceInfo>) {
    inputRouter.followAddedInputDevices(devices)
    emitter.emitRouteChange(RouteChangeReason.NEW_DEVICE_AVAILABLE)
  }

  fun onDevicesRemoved(devices: Array<out AudioDeviceInfo>) {
    inputRouter.forgetPreferredInputDeviceIfRemoved(devices)
    emitter.emitRouteChange(RouteChangeReason.OLD_DEVICE_UNAVAILABLE)
  }

  fun onCommunicationDeviceChanged(device: AudioDeviceInfo?) {
    inputRouter.onCommunicationRouteChanged(scoRouted = device?.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO)
  }

  fun onScoAudioStateChanged(connected: Boolean) = inputRouter.onCommunicationRouteChanged(scoRouted = connected)
}
