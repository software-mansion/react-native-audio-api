#include <HybridAudioAPIInstaller.hpp>
#include <NitroInvoker.hpp>

#include <audioapi/jsi/AudioAPIModuleInstaller.h>
#include <audioapi/jsi/events/JsEventLoop.h>

#include <memory>
#include <stdexcept>

namespace margelo::nitro::nitroaudioapi {

using namespace facebook;

const std::shared_ptr<const HybridClass> &HybridAudioAPIInstaller::Class::get() {
  static const auto hybridClass = HybridClass::create<Class>([](HybridClass &clazz) {
    clazz.registerRawHybridMethod("install", 0, &HybridAudioAPIInstaller::installIntoRuntime);
  });
  return hybridClass;
}

bool HybridAudioAPIInstaller::install() {
  throw std::logic_error("install() needs the runtime and is only callable from JavaScript.");
}

jsi::Value HybridAudioAPIInstaller::installIntoRuntime(
    jsi::Runtime &runtime,
    const jsi::Value & /*thisValue*/,
    const jsi::Value * /*args*/,
    size_t /*count*/) {
  auto eventLoop =
      std::make_shared<::audioapi::JsEventLoop>(std::make_unique<NitroInvoker>(runtime));

  initializeAudioSystem(eventLoop);
  ::audioapi::AudioAPIModuleInstaller::injectJSIBindings(&runtime, eventLoop);
  return {true};
}

} // namespace margelo::nitro::nitroaudioapi
