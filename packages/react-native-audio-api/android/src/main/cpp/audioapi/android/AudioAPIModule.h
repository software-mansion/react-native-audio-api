#pragma once

#include <ReactCommon/CallInvokerHolder.h>
#include <audioapi/android/system/JniAudioEventDispatcher.h>
#include <audioapi/jsi/AudioAPIModuleInstaller.h>
#include <audioapi/jsi/events/JsEventLoop.h>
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
  jni::local_ref<JniAudioEventDispatcher::jhybridobject> createEventDispatcher();

 private:
  friend HybridBase;

  jsi::Runtime *jsiRuntime_;
  std::shared_ptr<JsEventLoop> eventLoop_;

  AudioAPIModule(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<facebook::react::CallInvoker> &jsCallInvoker);
};

} // namespace audioapi
