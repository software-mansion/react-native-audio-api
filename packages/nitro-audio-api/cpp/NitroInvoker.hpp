#pragma once

#include <NitroModules/Dispatcher.hpp>
#include <audioapi/jsi/events/JsEventLoop.h>

#include <memory>
#include <utility>

namespace margelo::nitro::nitroaudioapi {

/// @brief Reaches JS through Nitro's dispatcher.
/// @note Relies on NitroUI's dispatcher for what `JsInvoker` asks: it drops tasks once the runtime
/// is invalidated and runs them in order, except on Android across a detach: tasks held while
/// detached run after those already queued when the host reattaches.
class NitroInvoker final : public ::audioapi::JsInvoker {
 public:
  explicit NitroInvoker(facebook::jsi::Runtime &runtime)
      : runtime_(&runtime), dispatcher_(Dispatcher::getRuntimeGlobalDispatcher(runtime)) {}

  void invokeAsync(Work &&work) noexcept override {
    if (auto dispatcher = dispatcher_.lock()) {
      dispatcher->runAsync([runtime = runtime_, work = std::move(work)]() { work(*runtime); });
    }
  }

 private:
  facebook::jsi::Runtime *runtime_;
  std::weak_ptr<Dispatcher> dispatcher_;
};

} // namespace margelo::nitro::nitroaudioapi
