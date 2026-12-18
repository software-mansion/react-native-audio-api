package com.swmansion.audioapi.system

import android.util.Log
import com.swmansion.audioapi.LogTag

/** Both directions of the input-routing bridge to the native recorder, see `NativeInputRouting.h`. */
object NativeInputRouting {
  private const val TAG = LogTag.PREFIX + "NativeInputRouting"

  init {
    System.loadLibrary("react-native-audio-api")
  }

  /**
   * Moves the active recording, if any, onto the input [AudioInputRouter.acquireInputRoute]
   * now hands out. Blocks while the stream reopens; never call it on the main thread.
   *
   * @return false when the recorder could not continue on the new input.
   */
  @JvmStatic
  external fun rerouteActiveCapture(): Boolean

  /** Oboe's `kUnspecified`: the platform picks the capture device. */
  private const val SYSTEM_DEFAULT_DEVICE_ID = 0

  /** Mirrors `kRoutingFailed` on the native side; never a valid device id. */
  private const val ROUTING_FAILED = -1

  /**
   * @return the id of the device the capture stream should open on,
   * [SYSTEM_DEFAULT_DEVICE_ID] to let the platform pick, or [ROUTING_FAILED].
   */
  @JvmStatic
  fun acquireInputRoute(): Int {
    // Not initialized, or torn down: fail, so no release is owed to a later routing.
    val routing = AudioSystem.routing ?: return ROUTING_FAILED
    return try {
      val route = routing.acquireInputRoute()

      if (route.routed) route.deviceId ?: SYSTEM_DEFAULT_DEVICE_ID else ROUTING_FAILED
    } catch (exception: RuntimeException) {
      Log.w(TAG, "Could not prepare the input route", exception)
      ROUTING_FAILED
    }
  }

  /**
   * Called by the recorder once its capture stream is open.
   * @param deviceId the device Oboe reports, [SYSTEM_DEFAULT_DEVICE_ID] when the platform does not say.
   */
  @JvmStatic
  fun captureStreamOpened(deviceId: Int) {
    try {
      AudioSystem.routing?.captureStreamOpened(deviceId.takeIf { it != SYSTEM_DEFAULT_DEVICE_ID })
    } catch (exception: RuntimeException) {
      Log.w(TAG, "Could not report the capture device", exception)
    }
  }

  /** See [com.swmansion.audioapi.system.routing.AudioRouting.outrankingCapturePreset]. */
  @JvmStatic
  fun outrankingCapturePreset(source: Int): String? =
    try {
      AudioSystem.routing?.outrankingCapturePreset(source)
    } catch (exception: RuntimeException) {
      Log.w(TAG, "Could not read the active captures", exception)
      null
    }

  @JvmStatic
  fun releaseInputRoute() {
    try {
      AudioSystem.routing?.releaseInputRoute()
    } catch (exception: RuntimeException) {
      Log.w(TAG, "Could not release the input route", exception)
    }
  }
}
