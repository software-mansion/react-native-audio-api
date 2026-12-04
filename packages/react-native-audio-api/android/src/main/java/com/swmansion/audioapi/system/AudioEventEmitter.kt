package com.swmansion.audioapi.system

import com.swmansion.audioapi.AudioAPIModule
import java.lang.ref.WeakReference

/** Sends system events to JS; drops them once the module is gone. */
class AudioEventEmitter(
  private val module: WeakReference<AudioAPIModule>,
) {
  fun emit(
    event: AudioEvent,
    body: Map<String, Any> = emptyMap(),
  ) {
    module.get()?.invokeHandlerWithEventNameAndEventBody(event.ordinal, body)
  }

  /** [reason] is a `RouteChangeReason` of the JS union. */
  fun emitRouteChange(reason: String) = emit(AudioEvent.ROUTE_CHANGE, mapOf("reason" to reason))
}
