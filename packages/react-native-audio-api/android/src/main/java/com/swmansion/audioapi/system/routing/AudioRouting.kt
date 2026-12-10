package com.swmansion.audioapi.system.routing

import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.CommunicationRoute
import com.swmansion.audioapi.system.RouteChangeReason

/**
 * The audio route, which Android keeps once per process (`AudioManager` state is the app's):
 * the communication device ([CommunicationRoute]), the capture device and Bluetooth
 * link the process-wide recorder records through ([AudioInputRouter], which the recorder reaches through
 * [com.swmansion.audioapi.system.NativeInputRouting]), and the devices JS can choose from
 * ([Parts.devicesInfo]). Its parts hold the one subscription to the system route events: the
 * router follows them, the current runtime's JS hears of added and removed devices and its
 * session of communication-device changes ([onCommunicationDeviceChanged]).
 *
 * The runtime's [com.swmansion.audioapi.system.AudioSystem] builds the parts ([parts]) and
 * [release]s them on cleanup, so the next runtime starts on a fresh route. The routes a recording
 * holds go down with its stream ([AudioInputRouter.releaseInputRoute]).
 */
object AudioRouting {
  class Parts(
    val communicationRoute: CommunicationRoute,
    val inputRouter: AudioInputRouter,
    val routeEvents: AudioRouteEvents,
    private val audioManager: AudioManager,
    private val inputDevices: InputDevices,
  ) {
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
  }

  /** Set once, under the object's lock; volatile so the recorder's threads read it without. */
  @Volatile
  private var builtParts: Parts? = null

  /** The current runtime's communication session's; null between runtimes. Main thread. */
  @Volatile
  var onCommunicationDeviceChanged: (() -> Unit)? = null

  /** The router the native recorder takes its routes from; null until the first runtime asked. */
  val inputRouter: AudioInputRouter?
    get() = builtParts?.inputRouter

  @Synchronized
  fun parts(context: Context): Parts = builtParts ?: build(context).also { builtParts = it }

  /** Drops the parts, once the recording stopped; the next [parts] builds them again. */
  @Synchronized
  fun release() {
    val released = builtParts ?: return
    builtParts = null

    released.routeEvents.unregister()
    released.inputRouter.cleanup()
    // Last: the recording's teardown can hand the route back to a session request that the
    // session's own release, posted to the main thread, has not withdrawn yet.
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      released.communicationRoute.release()
    }
  }

  private fun build(context: Context): Parts {
    val audioManager = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    val communicationRoute = CommunicationRoute(audioManager)
    val inputDevices = InputDevices(audioManager)
    val inputRouter =
      AudioInputRouter(
        inputDevices,
        BluetoothScoLink(audioManager, context, communicationRoute),
        AudioEventEmitter::emitRouteChange,
      )
    val routeEvents = AudioRouteEvents(audioManager, context, Handler(Looper.getMainLooper()), RouteEventDispatch(inputRouter))
    routeEvents.register()
    return Parts(communicationRoute, inputRouter, routeEvents, audioManager, inputDevices)
  }
}

/** Decides who hears each system route event: the router first, then the current runtime. */
private class RouteEventDispatch(
  private val inputRouter: AudioInputRouter,
) : AudioRouteEvents.Listener {
  override fun onDevicesAdded(devices: Array<out AudioDeviceInfo>) {
    inputRouter.followAddedInputDevices(devices)
    AudioEventEmitter.emitRouteChange(RouteChangeReason.NEW_DEVICE_AVAILABLE)
  }

  override fun onDevicesRemoved(devices: Array<out AudioDeviceInfo>) {
    inputRouter.forgetPreferredInputDeviceIfRemoved(devices)
    AudioEventEmitter.emitRouteChange(RouteChangeReason.OLD_DEVICE_UNAVAILABLE)
  }

  override fun onCommunicationDeviceChanged(device: AudioDeviceInfo?) {
    inputRouter.onCommunicationRouteChanged(scoRouted = device?.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO)
    AudioRouting.onCommunicationDeviceChanged?.invoke()
  }

  override fun onScoAudioStateChanged(connected: Boolean) = inputRouter.onCommunicationRouteChanged(scoRouted = connected)
}
