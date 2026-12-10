#pragma once

#include <ReactCommon/CallInvokerHolder.h>
#include <audioapi/AudioAPIRuntime.h>
#include <audioapi/android/system/AndroidAudioSystem.h>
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
      jni::alias_ref<facebook::react::CallInvokerHolder::javaobject> jsCallInvokerHolder,
      const jni::alias_ref<AndroidAudioSystem::JContext::javaobject> &applicationContext,
      const jni::alias_ref<AndroidAudioSystem::JArtworkLoader::javaobject> &artworkLoader);

  static void registerNatives();

  void installNative();

 private:
  friend HybridBase;

  jni::global_ref<AudioAPIModule::javaobject> javaPart_;
  AudioAPIRuntime audioAPI_;

  explicit AudioAPIModule(
      jni::alias_ref<AudioAPIModule::jhybridobject> &jThis,
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<facebook::react::CallInvoker> &jsCallInvoker,
      const jni::alias_ref<AndroidAudioSystem::JContext::javaobject> &applicationContext,
      const jni::alias_ref<AndroidAudioSystem::JArtworkLoader::javaobject> &artworkLoader);
};

} // namespace audioapi
