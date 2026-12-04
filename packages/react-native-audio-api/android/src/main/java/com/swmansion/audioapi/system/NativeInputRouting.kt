package com.swmansion.audioapi.system

import android.os.Build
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
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) {
      return SYSTEM_DEFAULT_DEVICE_ID
    }

    return try {
      val route = AudioSystem.routing.inputRouter.acquireInputRoute()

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
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) {
      return
    }

    try {
      AudioSystem.routing.inputRouter.captureStreamOpened(deviceId.takeIf { it != SYSTEM_DEFAULT_DEVICE_ID })
    } catch (exception: RuntimeException) {
      Log.w(TAG, "Could not report the capture device", exception)
    }
  }

  @JvmStatic
  fun releaseInputRoute() {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) {
      return
    }

    try {
      AudioSystem.routing.inputRouter.releaseInputRoute()
    } catch (exception: RuntimeException) {
      Log.w(TAG, "Could not release the input route", exception)
    }
  }
}
