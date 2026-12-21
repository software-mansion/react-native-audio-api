#include <audioapi/android/system/NativeRecorderControl.h>

#include <audioapi/core/inputs/ActiveRecorderHandle.h>
#include <audioapi/core/inputs/RecorderState.h>

#include <atomic>

namespace audioapi {

std::atomic<bool> NativeRecorderControl::isInterrupted_{false};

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
  return ActiveRecorderHandle::global().getCaptureSessionId();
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
