package com.swmansion.audioapi.system

import com.facebook.jni.HybridData

/**
 * Sends system events to the host's listeners, through the C++ `AudioEventDispatcher` it wraps.
 * Only C++ creates one (`JniAudioEventDispatcher`). Any thread; safe to call after the host is
 * gone, when no listener is left to receive the event.
 */
class AudioEventDispatcher private constructor(
  /** Read by fbjni, under this name. */
  private val mHybridData: HybridData,
) {
  fun broadcastEvent(
    event: AudioEvent,
    body: Map<String, Any> = emptyMap(),
  ) = broadcastEvent(event.ordinal, body)

  fun broadcastRouteChange(reason: RouteChangeReason) = broadcastEvent(AudioEvent.ROUTE_CHANGE, mapOf("reason" to reason.eventName))

  private external fun broadcastEvent(
    eventOrdinal: Int,
    body: Map<String, Any>,
  )
}
