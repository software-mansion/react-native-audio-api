package com.swmansion.audioapi.system

/**
 * Carries system events (focus, volume, routes, notification actions) to the JS listeners of
 * whichever host installed the audio API, so no sender holds a reference to its module.
 * Dropped while nothing is installed.
 */
object NativeAudioEvents {
  init {
    System.loadLibrary("react-native-audio-api")
  }

  fun dispatch(
    event: AudioEvent,
    body: Map<String, Any> = emptyMap(),
  ) = dispatch(event.ordinal, body)

  @JvmStatic
  private external fun dispatch(
    eventOrdinal: Int,
    eventBody: Map<String, Any>,
  )
}
