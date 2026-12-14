package com.swmansion.audioapi.system

import android.content.BroadcastReceiver
import android.content.Context
import android.content.IntentFilter
import android.os.Handler
import androidx.core.content.ContextCompat

/**
 * A system callback the module subscribes to. Both calls are idempotent, so a subscription that
 * is toggled at runtime can still be unregistered unconditionally on cleanup.
 */
interface SystemSubscription {
  fun register()

  fun unregister()
}

/**
 * [receiver] registered for [filter] on [context]. [exported] is needed for system broadcasts on
 * Android 14+; the module's own notification intents stay unexported. Callbacks run on
 * [handler]'s thread, the main thread when null.
 */
class BroadcastSubscription(
  private val context: Context,
  private val receiver: BroadcastReceiver,
  private val filter: IntentFilter,
  private val exported: Boolean,
  private val handler: Handler? = null,
) : SystemSubscription {
  /** Unregistering a receiver that is not registered throws. */
  private var registered = false

  override fun register() {
    if (registered) {
      return
    }

    val flags = if (exported) ContextCompat.RECEIVER_EXPORTED else ContextCompat.RECEIVER_NOT_EXPORTED
    ContextCompat.registerReceiver(context, receiver, filter, null, handler, flags)
    registered = true
  }

  override fun unregister() {
    if (!registered) {
      return
    }

    registered = false
    context.unregisterReceiver(receiver)
  }
}
