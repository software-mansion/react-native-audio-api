package com.swmansion.audioapi.system

/** The output device the native players open on, see `NativeOutputRouting.h`. */
object NativeOutputRouting {
  init {
    System.loadLibrary("react-native-audio-api")
  }

  /** Oboe's `kUnspecified`: the platform picks the output device. */
  private const val SYSTEM_DEFAULT_DEVICE_ID = 0

  /** Reopens the players; a waiting reopen reads the pin when it runs, so it covers later pins. */
  private val followWorker = CoalescingWorker()

  /**
   * Makes media output play on [deviceId], or on the platform's choice when null, and reopens
   * the live players onto it in the background. Returns at once, so it is safe on the main
   * thread and under the input router's locks.
   */
  @JvmStatic
  fun pinOutputDevice(deviceId: Int?) {
    storePinnedOutputDevice(deviceId ?: SYSTEM_DEFAULT_DEVICE_ID)
    followWorker.request(::followPinnedOutputDevice)
  }

  /** Stores the pin only; streams opened from now on use it. */
  @JvmStatic
  private external fun storePinnedOutputDevice(deviceId: Int)

  /** Reopens every live media player that is not on the current pin. Blocks while they reopen. */
  @JvmStatic
  private external fun followPinnedOutputDevice()
}
