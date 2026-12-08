package com.swmansion.audioapi.system.routing

import com.swmansion.audioapi.system.CoalescingWorker
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Runs the reroutes the router starts itself: moves a recording in progress onto the input the
 * router now hands out, off the calling (main) thread, because rerouting can wait for a
 * Bluetooth headset's link. One reroute runs at a time, and requests made while one waits
 * collapse into it.
 */
class CaptureRerouter(
  private val rerouteActiveCapture: () -> Boolean,
) {
  private val worker = CoalescingWorker()

  /** Set while a Bluetooth link is being re-established after it dropped. */
  private val linkRecoveryInFlight = AtomicBoolean(false)

  /** Does nothing when no recording is in progress. */
  fun reroute(onFinished: () -> Unit = {}) {
    val queued =
      worker.request {
        try {
          rerouteActiveCapture()
        } finally {
          onFinished()
        }
      }

    if (!queued) {
      onFinished()
    }
  }

  /** A reroute that brings a dropped Bluetooth link back; ignored while one is already in flight. */
  fun recoverBluetoothLink() {
    if (!linkRecoveryInFlight.compareAndSet(false, true)) {
      return
    }

    reroute(onFinished = { linkRecoveryInFlight.set(false) })
  }
}
