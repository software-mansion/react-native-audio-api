#include <NitroAudioAPI/HybridAudioAPIInstaller.hpp>
#include <NitroAudioAPI/PlatformHost.hpp>
#include <NitroModules/Dispatcher.hpp>

#include <audioapi/jsi/IJsThreadInvoker.h>

#include <memory>
#include <stdexcept>
#include <utility>

namespace margelo::nitro::nitroaudioapi {

using namespace facebook;

namespace {

/// Sends the audio API's JS-thread work through Nitro's dispatcher for the runtime. Weak, like
/// Nitro's own `Callback`: once the dispatcher is gone, so is its runtime, and the work is dropped
/// as `IJsThreadInvoker` requires.
class DispatcherJsInvoker final : public ::audioapi::IJsThreadInvoker {
 public:
  DispatcherJsInvoker(jsi::Runtime &runtime, std::weak_ptr<Dispatcher> dispatcher)
      : runtime_(&runtime), dispatcher_(std::move(dispatcher)) {}

  void invokeAsync(::audioapi::JsThreadWork &&work) noexcept override {
    if (auto dispatcher = dispatcher_.lock()) {
      dispatcher->runAsync([runtime = runtime_, work = std::move(work)]() { work(*runtime); });
    }
  }

 private:
  jsi::Runtime *runtime_;
  std::weak_ptr<Dispatcher> dispatcher_;
};

} // namespace

const std::shared_ptr<const HybridClass> &HybridAudioAPIInstaller::Class::get() {
  static const auto hybridClass = HybridClass::create<Class>([](HybridClass &clazz) {
    clazz.registerRawHybridMethod("install", 0, &HybridAudioAPIInstaller::installIntoRuntime);
  });
  return hybridClass;
}

bool HybridAudioAPIInstaller::install() {
  throw std::logic_error("AudioAPIInstaller.install() is registered as a raw JSI method.");
}

jsi::Value HybridAudioAPIInstaller::installIntoRuntime(
    jsi::Runtime &runtime,
    const jsi::Value & /*thisValue*/,
    const jsi::Value * /*args*/,
    size_t /*count*/) {
  installPlatformHost(
      runtime,
      std::make_shared<DispatcherJsInvoker>(
          runtime, Dispatcher::getRuntimeGlobalDispatcher(runtime)));
  return jsi::Value(true);
}

} // namespace margelo::nitro::nitroaudioapi
