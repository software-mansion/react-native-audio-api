#pragma once

#include <ReactCommon/CallInvokerHolder.h>
#include <fbjni/fbjni.h>

namespace audioapi {

using namespace facebook;

/// @brief React Native's adapter for `AudioAPIHost`: unwraps the runtime and the call invoker the
/// TurboModule hands over.
class AudioAPIModule : public jni::JavaClass<AudioAPIModule> {
 public:
  static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/AudioAPIModule;";

  static void registerNatives();

  static void installNative(
      jni::alias_ref<javaobject>,
      jlong jsContext,
      jni::alias_ref<react::CallInvokerHolder::javaobject> jsCallInvokerHolder);
};

} // namespace audioapi
