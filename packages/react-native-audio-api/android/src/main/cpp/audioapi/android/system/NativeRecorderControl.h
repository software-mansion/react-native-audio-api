#pragma once

#include <fbjni/fbjni.h>
#include <oboe/Oboe.h>

#include <atomic>
#include <cstdint>
#include <mutex>

namespace audioapi {

using namespace facebook;

/// @brief JNI statics that let Kotlin reach the active recorder without a JS runtime,
// e.g. from the recording-notification stop action after the app task was removed.
class NativeRecorderControl : public jni::JavaClass<NativeRecorderControl> {
 public:
  static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/system/NativeRecorderControl;";

  static void registerNatives();

  static jint stopActiveRecording(jni::alias_ref<jni::JClass>);
  static jint pauseActiveRecording(jni::alias_ref<jni::JClass>);
  static jint resumeActiveRecording(jni::alias_ref<jni::JClass>);
  static jint currentRecorderState(jni::alias_ref<jni::JClass>);

  /// @brief The audio session id of the open capture stream, 0 when there is none. Lets
  /// Kotlin find that stream among the system's active recording configurations.
  static jint activeCaptureSessionId(jni::alias_ref<jni::JClass>);

  /// @brief Publishes the id of a newly opened capture stream. A stream reopened within the same
  /// recording (the previous id not cleared) takes over its predecessor's silenced state until
  /// the system reports on it.
  /// @returns The id as published: 0 when the platform allocated none (OpenSL ES, API < 28).
  static int32_t publishCaptureSession(oboe::SessionId sessionId);

  /// @brief Clears the published id only if it is still @p sessionId, so a recorder that ends
  /// late does not hide the stream that replaced it.
  static void clearCaptureSession(int32_t sessionId);

  /// @brief Set from Kotlin when the system starts or stops silencing the capture with
  /// @p sessionId. Keyed by session, so a report about a stream that is gone never applies to
  /// the one that replaced it.
  /// @returns Whether the report changed the state of the published capture. An interruption event
  /// goes out only then, or it would describe a stream that was replaced meanwhile.
  static jboolean
  publishCaptureSilenced(jni::alias_ref<jni::JClass>, jint sessionId, jboolean silenced);

  /// @brief Whether @p sessionId is the capture the system silences. Lets Kotlin read the
  /// state it compares each report against from the one place that carries it over a reopen.
  static jboolean isSessionSilenced(jni::alias_ref<jni::JClass>, jint sessionId);

  /// @brief Whether the system silences the published capture, so the capture callback drops
  /// its audio. Audio thread.
  [[nodiscard]] static bool isCaptureSilenced();

 private:
  // A plain atomic rather than a read through ActiveRecorderHandle: the main thread reads it,
  // and the handle's mutex is held while a stop finalizes the file.
  // The audio thread reads both without the lock; relaxed, as no other data is published by them.
  static std::atomic<int32_t> captureSessionId_;
  static std::atomic<int32_t> silencedSessionId_;
  // Leaf lock for every write of the two ids: a stream reopening on another thread must not land
  // between a report's check and its write. Never taken on the audio thread.
  static std::mutex captureSessionMutex_;
};

} // namespace audioapi
