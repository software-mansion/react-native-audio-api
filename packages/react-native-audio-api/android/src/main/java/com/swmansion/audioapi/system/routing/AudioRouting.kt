package com.swmansion.audioapi.system.routing

import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.CommunicationRoute
import com.swmansion.audioapi.system.NativeRecorderControl
import com.swmansion.audioapi.system.RouteChangeReason
import java.util.concurrent.CopyOnWriteArraySet

/**
 * The audio route, which Android keeps once per process, as iOS keeps it in its `AVAudioSession`:
 * the communication device ([CommunicationRoute]), the capture device and Bluetooth link the
 * process-wide recorder records through ([AudioInputRouter], which the recorder reaches through
 * [com.swmansion.audioapi.system.NativeInputRouting]) following the system route events, and the
 * devices JS can choose from ([Parts.devicesInfo]).
 *
 * Every runtime's [com.swmansion.audioapi.system.AudioSystem] [attach]es while it lives: the first
 * builds it, the last to [detach] releases it, and the router's route changes reach every
 * attached runtime.
 */
object AudioRouting {
  class Parts(
    val communicationRoute: CommunicationRoute,
    val inputRouter: AudioInputRouter,
    internal val routeEvents: AudioRouteEvents,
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

  /** Written under the object's lock; volatile so the recorder's threads read it without. */
  @Volatile
  private var parts: Parts? = null

  /** The emitters of the attached runtimes. Guarded by the object's lock. */
  private val emitters = CopyOnWriteArraySet<AudioEventEmitter>()

  /** The router the native recorder takes its routes from; null while no runtime is attached. */
  val inputRouter: AudioInputRouter?
    get() = parts?.inputRouter

  @Synchronized
  fun attach(
    context: Context,
    emitter: AudioEventEmitter,
  ): Parts {
    emitters += emitter
    return parts ?: build(context).also { parts = it }
  }

  @Synchronized
  fun detach(emitter: AudioEventEmitter) {
    if (!emitters.remove(emitter) || emitters.isNotEmpty()) return
    val released = parts ?: return

    // No runtime is left to own a recording; it is stopped while the route it holds still exists.
    NativeRecorderControl.stop()
    parts = null

    released.routeEvents.unregister()
    released.inputRouter.cleanup()
    // Last: the recording's teardown above can hand the route back to a session request that the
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
        ::emitRouteChange,
      )
    val routeEvents = AudioRouteEvents(audioManager, context, Handler(Looper.getMainLooper()), RouterEvents(inputRouter))
    routeEvents.register()
    return Parts(communicationRoute, inputRouter, routeEvents, audioManager, inputDevices)
  }

  private fun emitRouteChange(reason: RouteChangeReason) = emitters.forEach { it.emitRouteChange(reason) }

  /** What the router follows; each runtime reports the same events to its JS itself. */
  private class RouterEvents(
    private val inputRouter: AudioInputRouter,
  ) : AudioRouteEvents.Listener {
    override fun onDevicesAdded(devices: Array<out AudioDeviceInfo>) = inputRouter.followAddedInputDevices(devices)

    override fun onDevicesRemoved(devices: Array<out AudioDeviceInfo>) = inputRouter.forgetPreferredInputDeviceIfRemoved(devices)

    override fun onCommunicationDeviceChanged(device: AudioDeviceInfo?) =
      inputRouter.onCommunicationRouteChanged(scoRouted = device?.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO)

    override fun onScoAudioStateChanged(connected: Boolean) = inputRouter.onCommunicationRouteChanged(scoRouted = connected)
  }
}
