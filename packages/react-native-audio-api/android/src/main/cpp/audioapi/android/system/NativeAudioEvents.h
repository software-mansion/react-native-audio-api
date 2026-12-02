#pragma once

#include <fbjni/fbjni.h>

namespace audioapi {

using namespace facebook;

/// @brief JNI statics that carry Kotlin system events (focus, volume, notification actions) to
/// whichever host installed the audio API, without holding a reference to its module.
class NativeAudioEvents : public jni::JavaClass<NativeAudioEvents> {
 public:
  static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/system/NativeAudioEvents;";

  static void registerNatives();

  static void dispatch(
      jni::alias_ref<jni::JClass>,
      jint eventOrdinal,
      jni::alias_ref<jni::JMap<jstring, jobject>> eventBody);
};

} // namespace audioapi
