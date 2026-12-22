#pragma once

#include <ReactCommon/CallInvoker.h>
#include <audioapi/jsi/events/JsEventLoop.h>

#include <memory>
#include <utility>

namespace audioapi {

/// @brief Reaches JS through React Native's `CallInvoker`.
/// @note The only shared header that may include React Native: everything else takes `JsInvoker` or
/// `JsEventLoop`, so it also builds for hosts without React Native.
class RNInvoker final : public JsInvoker {
 public:
  explicit RNInvoker(std::shared_ptr<facebook::react::CallInvoker> callInvoker)
      : callInvoker_(std::move(callInvoker)) {}

  void invokeAsync(Work &&work) noexcept override {
    callInvoker_->invokeAsync(std::move(work));
  }

 private:
  std::shared_ptr<facebook::react::CallInvoker> callInvoker_;
};

} // namespace audioapi
