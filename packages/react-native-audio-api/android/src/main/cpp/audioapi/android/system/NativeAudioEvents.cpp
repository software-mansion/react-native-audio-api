#include <audioapi/android/system/NativeAudioEvents.h>

#include <audioapi/android/AudioAPIHost.h>
#include <audioapi/android/JniEventPayloadParser.h>

namespace audioapi {

void NativeAudioEvents::registerNatives() {
  javaClassStatic()->registerNatives({
      makeNativeMethod("dispatch", NativeAudioEvents::dispatch),
  });
}

void NativeAudioEvents::dispatch(
    jni::alias_ref<jni::JClass> /*clazz*/,
    jint eventOrdinal,
    jni::alias_ref<jni::JMap<jstring, jobject>> eventBody) {
  auto event = static_cast<AudioEvent>(eventOrdinal);
  AudioAPIHost::dispatchEvent(event, buildPayloadFromJniMap(event, eventBody));
}

} // namespace audioapi
