package com.swmansion.audioapi.system.routing

import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import androidx.annotation.RequiresApi
import com.facebook.react.bridge.Arguments
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.bridge.ReadableMap
import com.swmansion.audioapi.system.AudioDeviceDescriptions
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.CommunicationRoute
import com.swmansion.audioapi.system.SystemSubscription
import com.swmansion.audioapi.system.session.AudioSession
import java.lang.ref.WeakReference

/**
 * The audio route: which input a recording captures from, and the system route events that move
 * it. Route events also reach [session], for its communication device.
 */
class AudioRouting(
  private val audioManager: AudioManager,
  reactContext: WeakReference<ReactApplicationContext>,
  context: Context,
  mainHandler: Handler,
  private val session: AudioSession,
  private val emitter: AudioEventEmitter,
  communicationRoute: CommunicationRoute,
) {
  val inputRouter =
    AudioInputRouter(audioManager, BluetoothScoLink(audioManager, reactContext, communicationRoute), ::dispatchRouteChange)

  /** Registered for the module's lifetime by the owner. */
  val subscriptions: List<SystemSubscription> =
    listOf(AudioRouteEvents(audioManager, context, mainHandler, RouteEventDispatch()))

  @RequiresApi(Build.VERSION_CODES.O)
  fun devicesInfo(): ReadableMap {
    val inputs = inputRouter.recordableInputs()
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

  private fun dispatchRouteChange(reason: RouteChangeReason) = emitter.emitRouteChange(reason.eventName)

  /** Hands each system route event to the components that act on it, on the main thread. */
  private inner class RouteEventDispatch : AudioRouteEvents.Listener {
    override fun onDevicesAdded(devices: Array<out AudioDeviceInfo>) {
      inputRouter.followAddedInputDevices(devices)
      dispatchRouteChange(RouteChangeReason.NEW_DEVICE_AVAILABLE)
    }

    override fun onDevicesRemoved(devices: Array<out AudioDeviceInfo>) {
      inputRouter.forgetPreferredInputDeviceIfRemoved(devices)
      dispatchRouteChange(RouteChangeReason.OLD_DEVICE_UNAVAILABLE)
    }

    override fun onCommunicationDeviceChanged(device: AudioDeviceInfo?) {
      inputRouter.onCommunicationRouteChanged(scoRouted = device?.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO)
      session.onCommunicationDeviceChanged()
    }

    override fun onScoAudioStateChanged(connected: Boolean) {
      // Android 12+ follows the communication device instead, which changes with the link.
      if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
        inputRouter.onCommunicationRouteChanged(scoRouted = connected)
      }
    }
  }
}
