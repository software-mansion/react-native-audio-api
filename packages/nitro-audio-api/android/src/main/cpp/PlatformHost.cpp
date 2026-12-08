#include <NitroAudioAPI/PlatformHost.hpp>

#include <audioapi/android/AudioAPIHost.h>
#include <audioapi/android/system/SystemNatives.h>

#include <mutex>
#include <utility>

namespace margelo::nitro::nitroaudioapi {

void installPlatformHost(
    facebook::jsi::Runtime &runtime,
    std::shared_ptr<::audioapi::IJsThreadInvoker> jsInvoker) {
  // The Kotlin system objects' natives live in this library; React Native registers them from its
  // JNI_OnLoad, here they are registered on the first install, from the JS thread.
  static std::once_flag registered;
  std::call_once(registered, ::audioapi::registerSystemNatives);

  ::audioapi::AudioAPIHost::install(runtime, std::move(jsInvoker));
}

} // namespace margelo::nitro::nitroaudioapi
