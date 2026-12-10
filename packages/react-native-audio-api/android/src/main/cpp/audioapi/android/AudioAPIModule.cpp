#include <audioapi/android/AudioAPIModule.h>
#include <audioapi/android/system/AndroidAudioSystem.h>
#include <audioapi/android/system/NativeFileInfo.hpp>
#include <audioapi/react/ReactJsThreadInvoker.h>
#include <memory>
#include <utility>

namespace audioapi {

using namespace facebook::jni;

AudioAPIModule::AudioAPIModule(
    jni::alias_ref<AudioAPIModule::jhybridobject> &jThis,
    jsi::Runtime *jsiRuntime,
    const std::shared_ptr<facebook::react::CallInvoker> &jsCallInvoker,
    const jni::alias_ref<AndroidAudioSystem::JContext::javaobject> &applicationContext,
    const jni::alias_ref<AndroidAudioSystem::JArtworkLoader::javaobject> &artworkLoader)
    : javaPart_(make_global(jThis)),
      audioAPI_(
          *jsiRuntime,
          std::make_shared<ReactJsThreadInvoker>(jsCallInvoker),
          std::in_place_type<AndroidAudioSystem>,
          applicationContext,
          artworkLoader) {}

jni::local_ref<AudioAPIModule::jhybriddata> AudioAPIModule::initHybrid(
    jni::alias_ref<jhybridobject> jThis,
    jlong jsContext,
    jni::alias_ref<facebook::react::CallInvokerHolder::javaobject> jsCallInvokerHolder,
    const jni::alias_ref<AndroidAudioSystem::JContext::javaobject> &applicationContext,
    const jni::alias_ref<AndroidAudioSystem::JArtworkLoader::javaobject> &artworkLoader) {
  auto jsCallInvoker = jsCallInvokerHolder->cthis()->getCallInvoker();
  auto *rnRuntime = reinterpret_cast<jsi::Runtime *>(jsContext);
  return makeCxxInstance(jThis, rnRuntime, jsCallInvoker, applicationContext, artworkLoader);
}

void AudioAPIModule::registerNatives() {
  registerHybrid({
      makeNativeMethod("initHybrid", AudioAPIModule::initHybrid),
      makeNativeMethod("installNative", AudioAPIModule::installNative),
  });
}

void AudioAPIModule::installNative() {
  // cache app directory paths on the attached thread
  NativeFileInfo::warmCache();

  audioAPI_.install();
}

} // namespace audioapi
