package com.swmansion.audioapi.system

/**
 * A failure the Android layer reports to JS, one constructor per failure, so a code always comes
 * with the same message. [code] is what a JS rejection carries; iOS rejects with the same codes
 * (`+[AudioAPIError codeOf:]`) for the failures both platforms have.
 */
class AudioAPIError private constructor(
  val code: String,
  message: String,
  cause: Throwable? = null,
) : RuntimeException(message, cause) {
  companion object {
    /** For a failure that is not an [AudioAPIError]. */
    const val UNKNOWN_CODE = "E_AUDIO_API"

    private const val SESSION_ACTIVATION = "SessionActivationError"
    private const val INPUT_DEVICE = "E_INPUT_DEVICE"
    private const val COMMUNICATION_DEVICE = "E_COMMUNICATION_DEVICE"
    private const val NOTIFICATION = "E_NOTIFICATION"

    fun notInitialized() =
      AudioAPIError("E_NOT_INITIALIZED", "The audio system is not initialized: the module is not installed or was invalidated.")

    /** The library was built with `disableAudioRecorder`. */
    fun recordingDisabled() =
      AudioAPIError(
        "E_RECORDER_DISABLED",
        "Recording is unavailable: react-native-audio-api was built with \"disableAudioRecorder\": true.",
      )

    /** The permission dialog could not be shown, e.g. with no foreground activity. */
    fun permissionRequestFailed(cause: Throwable) =
      AudioAPIError("E_PERMISSION_REQUEST", cause.message ?: "Failed to request the permission", cause)

    fun communicationSessionUnsupported() =
      AudioAPIError(SESSION_ACTIVATION, "Android communication sessions require Android 12 (API 31) or later")

    fun communicationFocusDenied() = AudioAPIError(SESSION_ACTIVATION, "Android denied voice-communication audio focus")

    fun communicationSessionActivationFailed(cause: Exception) =
      AudioAPIError(SESSION_ACTIVATION, cause.message ?: "Could not activate Android communication audio session", cause)

    fun inputDeviceNotFound(deviceId: String) = AudioAPIError(INPUT_DEVICE, "Input device with id $deviceId not found")

    fun preferredInputRejected() = AudioAPIError(INPUT_DEVICE, "The running recording could not continue on the selected input device.")

    fun communicationRoutingUnsupported() =
      AudioAPIError("E_UNSUPPORTED", "Communication-device routing requires Android 12 (API 31) or later")

    fun communicationDeviceMissing() = AudioAPIError("E_INVALID_COMMUNICATION_DEVICE", "A communication device is required")

    /** [name] is not a device JS defines. */
    fun communicationDeviceUnknown(name: String) = AudioAPIError(COMMUNICATION_DEVICE, "Unsupported communication device: $name")

    /** No connected device is the one [name] stands for. */
    fun communicationDeviceUnavailable(name: String) =
      AudioAPIError(COMMUNICATION_DEVICE, "Requested communication device is unavailable: $name")

    fun communicationDeviceRejected(name: String) =
      AudioAPIError(COMMUNICATION_DEVICE, "Android rejected requested communication device: $name")

    fun notificationTypeOrKeyMissing() = AudioAPIError(NOTIFICATION, "Type and key are required")

    fun notificationKeyMissing() = AudioAPIError(NOTIFICATION, "Key is required")

    fun notificationShowFailed(cause: Exception) = AudioAPIError(NOTIFICATION, cause.message ?: "Failed to show notification", cause)
  }
}
