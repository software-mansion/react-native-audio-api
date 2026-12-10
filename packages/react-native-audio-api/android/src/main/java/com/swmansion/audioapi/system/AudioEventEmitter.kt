package com.swmansion.audioapi.system

/** Sends system events to the JS of the current runtime (the native `AudioClients` decide which). */
object AudioEventEmitter {
  fun emit(
    event: AudioEvent,
    body: Map<String, Any> = emptyMap(),
  ) = AudioSystem.broadcastEvent(event.ordinal, body)

  fun emitRouteChange(reason: RouteChangeReason) = emit(AudioEvent.ROUTE_CHANGE, mapOf("reason" to reason.eventName))
}
