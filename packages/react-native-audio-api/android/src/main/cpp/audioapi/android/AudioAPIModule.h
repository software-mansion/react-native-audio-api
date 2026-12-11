#pragma once

#include <ReactCommon/CallInvokerHolder.h>
#include <audioapi/jsi/AudioAPIModuleInstaller.h>
#include <audioapi/jsi/JsAudioEventHandlerRegistry.h>
#include <audioapi/jsi/JsThreadInvoker.h>
#include <fbjni/fbjni.h>
#include <memory>

namespace audioapi {

using namespace facebook;

class AudioAPIModule : public jni::HybridClass<AudioAPIModule> {
 public:
  static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/AudioAPIModule;";

  static jni::local_ref<AudioAPIModule::jhybriddata> initHybrid(
      jni::alias_ref<jhybridobject> jThis,
      jlong jsContext,
      jni::alias_ref<facebook::react::CallInvokerHolder::javaobject> jsCallInvokerHolder);

  static void registerNatives();

  void injectJSIBindings();
  void invokeHandlerWithEventNameAndEventBody(
      jint eventOrdinal,
      jni::alias_ref<jni::JMap<jstring, jobject>> eventBody);

 private:
  friend HybridBase;

  jni::global_ref<AudioAPIModule::javaobject> javaPart_;
  jsi::Runtime *jsiRuntime_;
  std::shared_ptr<JsThreadInvoker> jsInvoker_;
  std::shared_ptr<JsAudioEventHandlerRegistry> audioEventHandlerRegistry_;

  explicit AudioAPIModule(
      jni::alias_ref<AudioAPIModule::jhybridobject> &jThis,
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<facebook::react::CallInvoker> &jsCallInvoker);
};

} // namespace audioapi
