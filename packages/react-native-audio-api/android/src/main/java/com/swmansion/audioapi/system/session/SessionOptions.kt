package com.swmansion.audioapi.system.session

import android.media.AudioDeviceInfo
import android.media.AudioManager
import com.swmansion.audioapi.system.AudioAPIError

/** Mirrors `AudioFocusType` in `src/system/types.ts`. */
enum class AudioFocusType(
  val jsName: String,
  /** The `AudioManager.AUDIOFOCUS_*` value requested for it. */
  val focusGain: Int,
) {
  GAIN("gain", AudioManager.AUDIOFOCUS_GAIN),
  GAIN_TRANSIENT("gainTransient", AudioManager.AUDIOFOCUS_GAIN_TRANSIENT),
  GAIN_TRANSIENT_EXCLUSIVE("gainTransientExclusive", AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_EXCLUSIVE),
  GAIN_TRANSIENT_MAY_DUCK("gainTransientMayDuck", AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK),
  ;

  companion object {
    /** Anything JS did not name falls back to [GAIN]. */
    fun fromJs(name: String?): AudioFocusType = entries.firstOrNull { it.jsName == name } ?: GAIN
  }
}

/** Mirrors `AndroidAudioMode` in `src/system/types.ts`. */
enum class AndroidAudioMode(
  val jsName: String,
) {
  IN_COMMUNICATION("inCommunication"),
  ;

  companion object {
    /** Null for no mode, including names JS does not define. */
    fun fromJs(name: String?): AndroidAudioMode? = entries.firstOrNull { it.jsName == name }
  }
}

/** Mirrors `CommunicationDevice` in `src/system/types.ts`. */
enum class CommunicationDevice(
  val jsName: String,
  /** The `AudioDeviceInfo.TYPE_*` to route to; null hands the choice back to the platform. */
  val deviceType: Int?,
) {
  SPEAKER("speaker", AudioDeviceInfo.TYPE_BUILTIN_SPEAKER),
  EARPIECE("earpiece", AudioDeviceInfo.TYPE_BUILTIN_EARPIECE),
  SYSTEM_DEFAULT("systemDefault", null),
  ;

  companion object {
    /** Throws an [AudioAPIError] for a name JS does not define. */
    fun fromJs(name: String): CommunicationDevice =
      entries.firstOrNull { it.jsName == name } ?: throw AudioAPIError.communicationDeviceUnknown(name)
  }
}
