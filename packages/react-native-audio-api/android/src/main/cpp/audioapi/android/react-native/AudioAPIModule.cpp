#include <audioapi/android/react-native/AudioAPIModule.h>
#include <audioapi/android/system/NativeFileInfo.hpp>
#include <audioapi/jsi/react-native/RNInvoker.h>
#include <memory>

namespace audioapi {

using namespace facebook::jni;

AudioAPIModule::AudioAPIModule(
    jsi::Runtime *jsiRuntime,
    const std::shared_ptr<facebook::react::CallInvoker> &jsCallInvoker)
    : jsiRuntime_(jsiRuntime),
      eventLoop_(std::make_shared<JsEventLoop>(std::make_unique<RNInvoker>(jsCallInvoker))) {}

jni::local_ref<AudioAPIModule::jhybriddata> AudioAPIModule::initHybrid(
    jni::alias_ref<jhybridobject> /*jThis*/,
    jlong jsContext,
    jni::alias_ref<facebook::react::CallInvokerHolder::javaobject> jsCallInvokerHolder) {
  auto jsCallInvoker = jsCallInvokerHolder->cthis()->getCallInvoker();
  auto *rnRuntime = reinterpret_cast<jsi::Runtime *>(jsContext);
  return makeCxxInstance(rnRuntime, jsCallInvoker);
}

void AudioAPIModule::registerNatives() {
  registerHybrid({
      makeNativeMethod("initHybrid", AudioAPIModule::initHybrid),
      makeNativeMethod("injectJSIBindings", AudioAPIModule::injectJSIBindings),
      makeNativeMethod("createEventDispatcher", AudioAPIModule::createEventDispatcher),
  });
}

void AudioAPIModule::injectJSIBindings() {
  // cache app directory paths on the attached thread
  NativeFileInfo::warmCache();

  AudioAPIModuleInstaller::injectJSIBindings(jsiRuntime_, eventLoop_);
}

jni::local_ref<JniAudioEventDispatcher::jhybridobject> AudioAPIModule::createEventDispatcher() {
  return JniAudioEventDispatcher::newObjectCxxArgs(eventLoop_);
}

} // namespace audioapi
