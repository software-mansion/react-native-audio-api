#pragma once

#include <ReactCommon/CallInvoker.h>
#include <audioapi/jsi/JsCallInvoker.h>

#include <memory>
#include <utility>

namespace audioapi {

/// @brief React Native's `CallInvoker` as a `JsCallInvoker`.
/// @note The only shared header that may include React Native: everything else takes
/// `JsCallInvoker`, so it also builds for hosts without React Native.
class RNCallInvoker final : public JsCallInvoker {
 public:
  explicit RNCallInvoker(std::shared_ptr<facebook::react::CallInvoker> callInvoker)
      : callInvoker_(std::move(callInvoker)) {}

  void invokeAsync(JsCall &&call) noexcept override {
    callInvoker_->invokeAsync(std::move(call));
  }

 private:
  std::shared_ptr<facebook::react::CallInvoker> callInvoker_;
};

} // namespace audioapi
