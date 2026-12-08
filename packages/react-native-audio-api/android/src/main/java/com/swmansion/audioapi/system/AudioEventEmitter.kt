package com.swmansion.audioapi.system

/** Sends system events to JS through whichever host installed the audio API ([NativeAudioEvents]). */
class AudioEventEmitter {
  fun emit(
    event: AudioEvent,
    body: Map<String, Any> = emptyMap(),
  ) = NativeAudioEvents.dispatch(event, body)

  fun emitRouteChange(reason: RouteChangeReason) = emit(AudioEvent.ROUTE_CHANGE, mapOf("reason" to reason.eventName))
}
