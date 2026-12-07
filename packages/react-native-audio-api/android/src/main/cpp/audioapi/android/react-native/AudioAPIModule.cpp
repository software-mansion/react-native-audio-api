#include <audioapi/android/AudioAPIHost.h>
#include <audioapi/android/react-native/AudioAPIModule.h>
#include <audioapi/react-native/ReactJsThreadInvoker.h>

#include <memory>

namespace audioapi {

void AudioAPIModule::registerNatives() {
  javaClassStatic()->registerNatives({
      makeNativeMethod("installNative", AudioAPIModule::installNative),
  });
}

void AudioAPIModule::installNative(
    jni::alias_ref<javaobject> /*self*/,
    jlong jsContext,
    jni::alias_ref<react::CallInvokerHolder::javaobject> jsCallInvokerHolder) {
  auto *runtime = reinterpret_cast<jsi::Runtime *>(jsContext);
  AudioAPIHost::install(
      *runtime,
      std::make_shared<ReactJsThreadInvoker>(jsCallInvokerHolder->cthis()->getCallInvoker()));
}

} // namespace audioapi
