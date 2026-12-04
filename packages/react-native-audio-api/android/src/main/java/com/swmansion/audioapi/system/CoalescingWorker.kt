package com.swmansion.audioapi.system

import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Runs requested tasks one at a time on its own thread, folding requests made while one waits
 * into that one. Suits work that always acts on the latest state, so the waiting run covers
 * every request made before it starts.
 *
 * Its one thread exits when idle, so the worker needs no shutdown, which a late device
 * callback would otherwise hit.
 */
class CoalescingWorker {
  private val executor = ThreadPoolExecutor(0, 1, KEEP_ALIVE_S, TimeUnit.SECONDS, LinkedBlockingQueue())

  /** Set while a run waits in [executor]. */
  private val pending = AtomicBoolean(false)

  /** @return false when a run was already waiting, which covers this request instead of [task]. */
  fun request(task: () -> Unit): Boolean {
    if (pending.getAndSet(true)) {
      return false
    }

    executor.execute {
      // Cleared before running, so a request made from here on queues a run of its own.
      pending.set(false)
      task()
    }
    return true
  }

  private companion object {
    const val KEEP_ALIVE_S = 15L
  }
}
