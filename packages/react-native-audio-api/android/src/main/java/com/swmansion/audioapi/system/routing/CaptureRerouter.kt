package com.swmansion.audioapi.system.routing

import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit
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
  /**
   * Its one thread exits when idle, so the executor needs no shutdown, which a device callback
   * arriving after cleanup would otherwise hit.
   */
  private val executor = ThreadPoolExecutor(0, 1, THREAD_KEEP_ALIVE_S, TimeUnit.SECONDS, LinkedBlockingQueue())

  /** Set while a reroute waits in [executor]; it covers any request made meanwhile. */
  private val reroutePending = AtomicBoolean(false)

  /** Set while a Bluetooth link is being re-established after it dropped. */
  private val linkRecoveryInFlight = AtomicBoolean(false)

  /** Does nothing when no recording is in progress. */
  fun reroute(onFinished: () -> Unit = {}) {
    if (reroutePending.getAndSet(true)) {
      onFinished()
      return
    }

    executor.execute {
      // Cleared before rerouting, so a request made from here on queues a reroute of its own.
      reroutePending.set(false)
      try {
        rerouteActiveCapture()
      } finally {
        onFinished()
      }
    }
  }

  /** A reroute that brings a dropped Bluetooth link back; ignored while one is already in flight. */
  fun recoverBluetoothLink() {
    if (!linkRecoveryInFlight.compareAndSet(false, true)) {
      return
    }

    reroute(onFinished = { linkRecoveryInFlight.set(false) })
  }

  private companion object {
    const val THREAD_KEEP_ALIVE_S = 15L
  }
}
