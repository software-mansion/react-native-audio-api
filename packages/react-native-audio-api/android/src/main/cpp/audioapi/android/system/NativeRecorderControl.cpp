#include <audioapi/android/system/NativeRecorderControl.h>

#include <audioapi/core/inputs/ActiveRecorderHandle.h>
#include <audioapi/core/inputs/RecorderState.h>

#include <algorithm>
#include <mutex>

namespace audioapi {

std::atomic<int32_t> NativeRecorderControl::captureSessionId_{0};
std::atomic<int32_t> NativeRecorderControl::silencedSessionId_{0};
std::mutex NativeRecorderControl::captureSessionMutex_;

namespace {

jint toOrdinal(RecorderState state) {
  return static_cast<jint>(state);
}

} // namespace

void NativeRecorderControl::registerNatives() {
  javaClassStatic()->registerNatives({
      makeNativeMethod("stopActiveRecording", NativeRecorderControl::stopActiveRecording),
      makeNativeMethod("pauseActiveRecording", NativeRecorderControl::pauseActiveRecording),
      makeNativeMethod("resumeActiveRecording", NativeRecorderControl::resumeActiveRecording),
      makeNativeMethod("currentRecorderState", NativeRecorderControl::currentRecorderState),
      makeNativeMethod("activeCaptureSessionId", NativeRecorderControl::activeCaptureSessionId),
      makeNativeMethod("publishCaptureSilenced", NativeRecorderControl::publishCaptureSilenced),
      makeNativeMethod("isSessionSilenced", NativeRecorderControl::isSessionSilenced),
  });
}

jint NativeRecorderControl::stopActiveRecording(jni::alias_ref<jni::JClass> /*clazz*/) {
  return toOrdinal(ActiveRecorderHandle::global().stopAndReturnState());
}

jint NativeRecorderControl::pauseActiveRecording(jni::alias_ref<jni::JClass> /*clazz*/) {
  return toOrdinal(ActiveRecorderHandle::global().pause());
}

jint NativeRecorderControl::resumeActiveRecording(jni::alias_ref<jni::JClass> /*clazz*/) {
  return toOrdinal(ActiveRecorderHandle::global().resume());
}

jint NativeRecorderControl::currentRecorderState(jni::alias_ref<jni::JClass> /*clazz*/) {
  return toOrdinal(ActiveRecorderHandle::global().currentState());
}

jint NativeRecorderControl::activeCaptureSessionId(jni::alias_ref<jni::JClass> /*clazz*/) {
  return captureSessionId_.load(std::memory_order_relaxed);
}

int32_t NativeRecorderControl::publishCaptureSession(oboe::SessionId sessionId) {
  const int32_t published = std::max(static_cast<int32_t>(sessionId), 0);
  std::scoped_lock lock(captureSessionMutex_);
  int32_t previous = captureSessionId_.exchange(published, std::memory_order_relaxed);
  // mute new session if old one was also muted
  if (previous != 0) {
    silencedSessionId_.compare_exchange_strong(previous, published, std::memory_order_relaxed);
  }
  return published;
}

void NativeRecorderControl::clearCaptureSession(int32_t sessionId) {
  if (sessionId != 0) {
    std::scoped_lock lock(captureSessionMutex_);
    captureSessionId_.compare_exchange_strong(sessionId, 0, std::memory_order_relaxed);
  }
}

jboolean NativeRecorderControl::publishCaptureSilenced(
    jni::alias_ref<jni::JClass> /*clazz*/,
    jint sessionId,
    jboolean silenced) {
  const bool isSilenced = silenced != JNI_FALSE;

  std::scoped_lock lock(captureSessionMutex_);
  if (sessionId == 0 || captureSessionId_.load(std::memory_order_relaxed) != sessionId) {
    return JNI_FALSE;
  }
  const bool wasSilenced = silencedSessionId_.load(std::memory_order_relaxed) == sessionId;
  if (wasSilenced == isSilenced) {
    return JNI_FALSE;
  }
  silencedSessionId_.store(isSilenced ? sessionId : 0, std::memory_order_relaxed);
  return JNI_TRUE;
}

jboolean NativeRecorderControl::isSessionSilenced(
    jni::alias_ref<jni::JClass> /*clazz*/,
    jint sessionId) {
  return static_cast<jboolean>(
      sessionId != 0 && silencedSessionId_.load(std::memory_order_relaxed) == sessionId);
}

bool NativeRecorderControl::isCaptureSilenced() {
  const auto sessionId = captureSessionId_.load(std::memory_order_relaxed);
  return sessionId != 0 && silencedSessionId_.load(std::memory_order_relaxed) == sessionId;
}

} // namespace audioapi
