#pragma once

#include <fbjni/fbjni.h>

#include <atomic>
#include <cstdint>

namespace audioapi {

using namespace facebook;

/// @brief JNI statics that let Kotlin reach the active recorder without a JS runtime,
// e.g. from the recording-notification stop action after the app task was removed.
class NativeRecorderControl : public jni::JavaClass<NativeRecorderControl> {
 public:
  static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/system/NativeRecorderControl;";

  /// What Kotlin reads when no capture stream can be matched.
  static constexpr int32_t kNoCaptureSessionId = 0;

  static void registerNatives();

  static jint stopActiveRecording(jni::alias_ref<jni::JClass>);
  static jint pauseActiveRecording(jni::alias_ref<jni::JClass>);
  static jint resumeActiveRecording(jni::alias_ref<jni::JClass>);
  static jint currentRecorderState(jni::alias_ref<jni::JClass>);

  /// @brief The audio session id of the active recorder's capture stream, or
  /// kNoCaptureSessionId when no recorder holds the session. Lets Kotlin find that stream among
  /// the system's active recording configurations.
  static jint activeCaptureSessionId(jni::alias_ref<jni::JClass>);

  /// @brief Set by the input when it opens a stream, before starting it. Kept after the stream
  /// closes, so a rerouted recording keeps its interruption until the new stream replaces it.
  static void setCaptureSessionId(int32_t sessionId);

  /// @brief Set from Kotlin when the system starts or stops silencing the open capture. A report
  /// that races a reopen may describe the previous stream; the new stream's own report, sent once
  /// it starts, corrects it.
  /// @returns Whether the state changed.
  static jboolean publishCaptureInterrupted(jni::alias_ref<jni::JClass>, jboolean interrupted);

  /// @brief Whether a recording is running and interrupted. The state alone outlasts a
  /// pause or a stop until the system reports the stopped stream.
  static jboolean isActiveRecordingInterrupted(jni::alias_ref<jni::JClass>);

  /// @brief Resets the state without an event, for a new recording or a pause.
  static void clearCaptureInterrupted();

  /// @brief Whether the system silences the open capture, so the capture callback drops its
  /// audio. Any thread.
  [[nodiscard]] static bool isCaptureInterrupted();

 private:
  static std::atomic<bool> isInterrupted_;
  static std::atomic<int32_t> captureSessionId_;
};

} // namespace audioapi
