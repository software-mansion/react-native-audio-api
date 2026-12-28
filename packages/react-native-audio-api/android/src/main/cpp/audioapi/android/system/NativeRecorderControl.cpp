#include <audioapi/android/system/NativeRecorderControl.h>

#include <audioapi/core/inputs/ActiveRecorderHandle.h>
#include <audioapi/core/inputs/RecorderState.h>

#include <atomic>

namespace audioapi {

std::atomic<bool> NativeRecorderControl::isInterrupted_{false};
std::atomic<int32_t> NativeRecorderControl::captureSessionId_{kNoCaptureSessionId};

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
      makeNativeMethod(
          "publishCaptureInterrupted", NativeRecorderControl::publishCaptureInterrupted),
      makeNativeMethod(
          "isActiveRecordingInterrupted", NativeRecorderControl::isActiveRecordingInterrupted),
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
  // Without a recorder, a closed stream that is still listed must not be matched.
  if (ActiveRecorderHandle::global().currentState() == RecorderState::Idle) {
    return kNoCaptureSessionId;
  }
  // Relaxed: the id is only compared with the listed ones, no other memory is read through it.
  return captureSessionId_.load(std::memory_order_relaxed);
}

void NativeRecorderControl::setCaptureSessionId(int32_t sessionId) {
  // Relaxed: the id publishes no other data, and a stale read is corrected by the next callback.
  captureSessionId_.store(sessionId, std::memory_order_relaxed);
}

jboolean NativeRecorderControl::publishCaptureInterrupted(
    jni::alias_ref<jni::JClass> /*clazz*/,
    jboolean interrupted) {
  const bool isInterrupted = interrupted != JNI_FALSE;
  const bool wasInterrupted = isInterrupted_.exchange(isInterrupted, std::memory_order_relaxed);
  return static_cast<jboolean>(wasInterrupted != isInterrupted);
}

jboolean NativeRecorderControl::isActiveRecordingInterrupted(
    jni::alias_ref<jni::JClass> /*clazz*/) {
  return static_cast<jboolean>(
      isCaptureInterrupted() &&
      ActiveRecorderHandle::global().currentState() == RecorderState::Recording);
}

void NativeRecorderControl::clearCaptureInterrupted() {
  isInterrupted_.store(false, std::memory_order_relaxed);
}

bool NativeRecorderControl::isCaptureInterrupted() {
  return isInterrupted_.load(std::memory_order_relaxed);
}

} // namespace audioapi
