package com.swmansion.audioapi.system.routing

import android.media.AudioDeviceInfo
import com.swmansion.audioapi.system.AudioAPIError
import com.swmansion.audioapi.system.NativeInputRouting
import com.swmansion.audioapi.system.RouteChangeReason

/**
 * Decides which input device a recording captures from and brings up the routing that
 * device needs.
 *
 * The choice is either the device selected through `setInputDevice`, or, when nothing is
 * selected, the external mic the system should prefer. Recorders take their device from
 * [acquireInputRoute] and give it back through [releaseInputRoute]. The selection and the count of
 * routes handed out share one lock, which decides when the Bluetooth link may be torn down.
 */
class AudioInputRouter(
  private val inputDevices: InputDevices,
  private val bluetoothScoLink: BluetoothScoLink,
  private val dispatchRouteChange: (RouteChangeReason) -> Unit,
  /** Moves the active recording onto the input this router now hands out; blocks while it reopens. */
  private val rerouteActiveCapture: () -> Boolean = NativeInputRouting::rerouteActiveCapture,
) {
  /** Guards [preferredInputDeviceId] and [acquiredInputRouteCount]. */
  private val inputSelectionLock = Any()

  /**
   * Null means the platform picks the capture device.
   *
   * Written under [inputSelectionLock]; volatile so it can be read without.
   */
  @Volatile
  var preferredInputDeviceId: Int? = null
    private set

  /**
   * Routes acquired and not yet released. Only one recording runs at a time, but a reroute
   * still waiting for its route keeps holding it after a newer reroute takes over, so this
   * is a count and not a flag. Guarded by [inputSelectionLock].
   */
  private var acquiredInputRouteCount = 0

  /** The device the latest [acquireInputRoute] handed out, null for the system default. */
  @Volatile
  private var routedInputDeviceId: Int? = null

  /**
   * The device the open capture stream reports.
   */
  @Volatile
  var activeInputDeviceId: Int? = null
    private set

  private val rerouter = CaptureRerouter(rerouteActiveCapture)

  /** The input `getDevicesInfo().currentInputs` reports: the capturing device, else the selection. */
  val currentInputDeviceId: Int?
    get() = activeInputDeviceId ?: preferredInputDeviceId

  fun captureStreamOpened(deviceId: Int?) {
    if (deviceId == activeInputDeviceId) {
      return
    }

    activeInputDeviceId = deviceId
    dispatchRouteChange(RouteChangeReason.CONFIGURATION_CHANGE)
  }

  /** What [acquireInputRoute] hands a recorder. */
  class InputRoute(
    /** Device to open the capture stream on, or null for the system default. */
    val deviceId: Int?,
    /** False when the routing that device needs could not be set up. */
    val routed: Boolean,
  )

  fun findInputDevice(deviceId: String): AudioDeviceInfo? = inputDevices.recordable().firstOrNull { it.id.toString() == deviceId }

  /**
   * A running or paused recording is moved onto the new choice before this returns, which
   * blocks while its stream reopens; never call it on the main thread.
   *
   * @param device null hands the choice back to the system.
   * @return false when a recording was running and could not continue on the new input,
   *   in which case the previous selection stays in place if it is still connected.
   * @throws AudioAPIError when [device] is no longer connected.
   */
  fun setPreferredInputDevice(device: AudioDeviceInfo?): Boolean {
    val previousInputDeviceId =
      synchronized(inputSelectionLock) {
        // Looked up under the lock: the callback of a later removal waits for it, then clears the
        // selection. Looked up before it, the callback could run first and leave a dead id selected.
        if (device != null && inputDevices.find(device.id) == null) {
          throw AudioAPIError.inputDeviceNotFound(device.id.toString())
        }

        if (device?.id == preferredInputDeviceId) {
          return true
        }

        val previous = preferredInputDeviceId
        preferredInputDeviceId = device?.id
        previous
      }

    // Does nothing when no recording is in progress.
    if (rerouteActiveCapture()) {
      return true
    }

    // The recording stopped instead of moving, so a selection that never took effect is not
    // kept for the next one. A newer selection made meanwhile wins. The previous device may have
    // been removed during the reroute, when its removal callback had no selection to clear.
    synchronized(inputSelectionLock) {
      if (preferredInputDeviceId == device?.id) {
        preferredInputDeviceId = previousInputDeviceId?.takeIf { inputDevices.find(it) != null }
      }
    }

    return false
  }

  /**
   * Moves a recording in progress onto an external mic that just connected, when the input
   * is left to the system and that mic is now the one [InputDevices.automatic] prefers.
   */
  fun followAddedInputDevices(addedDevices: Array<out AudioDeviceInfo>) {
    val followsSystemInput = preferredInputDeviceId == null

    if (!followsSystemInput || addedDevices.none(InputDevices::isAutomaticInputCandidate)) {
      return
    }

    val preferredInput = inputDevices.automatic()

    if (preferredInput == null || preferredInput.id == routedInputDeviceId) {
      return
    }

    rerouter.reroute()
  }

  /**
   * Tells a recorder about to open its capture stream which device to open it on, after
   * bringing up the routing that device needs and waiting for it.
   *
   * Blocks while a Bluetooth headset's link comes up, so never call it on the main thread.
   * Every call must be balanced by [releaseInputRoute], also when the route reports `routed = false`.
   */
  fun acquireInputRoute(): InputRoute {
    val selectedInputDeviceId =
      synchronized(inputSelectionLock) {
        acquiredInputRouteCount++
        preferredInputDeviceId
      }

    // Outside the lock, so the wait cannot stall the device-removal callback on the main thread.
    if (selectedInputDeviceId != null) {
      val selectedInput = inputDevices.find(selectedInputDeviceId)
      val routed = selectedInput == null || prepareCaptureRouting(selectedInput)
      routedInputDeviceId = selectedInputDeviceId
      return InputRoute(selectedInputDeviceId, routed)
    }

    routedInputDeviceId = automaticInputId()
    return InputRoute(routedInputDeviceId, routed = true)
  }

  /**
   * Gives back a route from [acquireInputRoute]; the last one tears the routing down and
   * clears the capturing device, since no stream is open anymore.
   */
  fun releaseInputRoute() {
    val wasLastCapture =
      synchronized(inputSelectionLock) {
        acquiredInputRouteCount = (acquiredInputRouteCount - 1).coerceAtLeast(0)
        tearDownLinkIfUnused(routesHeldByCaller = 0)
      }

    if (!wasLastCapture) {
      return
    }

    if (activeInputDeviceId != null) {
      activeInputDeviceId = null
      dispatchRouteChange(RouteChangeReason.CONFIGURATION_CHANGE)
    }
  }

  /**
   * Takes a change of the communication route: whether the platform now routes communication
   * to a Bluetooth headset.
   */
  fun onCommunicationRouteChanged(scoRouted: Boolean) {
    if (bluetoothScoLink.onCommunicationRouteChanged(scoRouted)) {
      recoverLostBluetoothLink()
    }
  }

  /**
   * Brings a Bluetooth headset mic back after the platform dropped a link it had accepted
   * while the headset stayed connected. [BluetoothScoLink.bringUp] waits for the platform to
   * accept the headset, but the link itself comes up afterward and can fail to, most often
   * on a headset picked right as it connects;
   */
  private fun recoverLostBluetoothLink() {
    if (bluetoothInputInUse() == null) {
      return
    }

    rerouter.recoverBluetoothLink()
  }

  /** The connected Bluetooth headset mic the current choice captures from, if it is one. */
  private fun bluetoothInputInUse(): AudioDeviceInfo? {
    val selectedInputDeviceId = preferredInputDeviceId
    val input =
      if (selectedInputDeviceId != null) {
        inputDevices.find(selectedInputDeviceId)
      } else {
        inputDevices.automatic()
      }

    return input?.takeIf { it.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO }
  }

  /**
   * Returns the selection to the system default when the selected device is among
   * [removedDevices]. A reconnected device gets a new id, so the old one would make
   * every later capture stream ask for a device that no longer exists.
   */
  fun forgetPreferredInputDeviceIfRemoved(removedDevices: Array<out AudioDeviceInfo>) {
    synchronized(inputSelectionLock) {
      val selectedInputDeviceId = preferredInputDeviceId ?: return

      if (removedDevices.none { it.id == selectedInputDeviceId }) {
        return
      }

      // Cleared even while a capture runs: the disconnect is tearing that stream down anyway.
      preferredInputDeviceId = null
    }

    bluetoothScoLink.tearDown()
  }

  /** Tears down any routing still up, for when the module goes away mid-recording. */
  fun cleanup() {
    bluetoothScoLink.tearDown()
  }

  /**
   * The id of [InputDevices.automatic], or null to leave the choice to the platform.
   *
   * Unlike an explicit selection, a headset whose link does not come up is not an error:
   * the capture falls back to the platform's default input.
   */
  private fun automaticInputId(): Int? {
    val input = inputDevices.automatic() ?: return null

    if (!prepareCaptureRouting(input)) {
      // A newer reroute may still be waiting for this link; the last release tears it down then.
      tearDownLinkIfUnused(routesHeldByCaller = 1)
      return null
    }

    return input.id
  }

  /**
   * Tears the link down when no route besides the caller's own is held. Checked and torn down
   * under [inputSelectionLock]: every acquire counts itself there before bringing the link up,
   * so the teardown cannot cancel a link another route is waiting for.
   */
  private fun tearDownLinkIfUnused(routesHeldByCaller: Int): Boolean =
    synchronized(inputSelectionLock) {
      val unused = acquiredInputRouteCount == routesHeldByCaller
      if (unused) {
        bluetoothScoLink.tearDown()
      }
      unused
    }

  private fun prepareCaptureRouting(input: AudioDeviceInfo): Boolean {
    if (input.type != AudioDeviceInfo.TYPE_BLUETOOTH_SCO) {
      return true
    }

    return bluetoothScoLink.bringUp(input)
  }
}
