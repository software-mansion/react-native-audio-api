package com.swmansion.audioapi.system

object LogTag {
  /**
   * Starts every logcat tag the library writes, so its lines can be told apart from the app's
   * and filtered (`adb logcat | grep RNAudioAPI`). Mirrors `RN_AUDIO_API_LOG_TAG` on the native side.
   */
  const val PREFIX = "RNAudioAPI."
}
