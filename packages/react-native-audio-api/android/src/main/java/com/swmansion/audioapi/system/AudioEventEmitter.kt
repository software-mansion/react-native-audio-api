package com.swmansion.audioapi.system

/** Sends system events to the JS of the runtime [runtimeId] names (the native `AudioSystem` assigns it). */
class AudioEventEmitter(
  private val runtimeId: Int,
) {
  fun emit(
    event: AudioEvent,
    body: Map<String, Any> = emptyMap(),
  ) = AudioSystem.broadcastEvent(runtimeId, event.ordinal, body)

  fun emitRouteChange(reason: RouteChangeReason) = emit(AudioEvent.ROUTE_CHANGE, mapOf("reason" to reason.eventName))
}
