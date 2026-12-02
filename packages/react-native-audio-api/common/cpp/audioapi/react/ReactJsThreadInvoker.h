#pragma once

#include <ReactCommon/CallInvoker.h>
#include <audioapi/jsi/IJsThreadInvoker.h>

#include <memory>
#include <utility>

namespace audioapi {

/// @brief React Native's `CallInvoker` as an `IJsThreadInvoker`.
/// @note The only shared header that may include React Native: everything else takes
/// `IJsThreadInvoker`, so it also builds for hosts without React Native.
class ReactJsThreadInvoker final : public IJsThreadInvoker {
 public:
  explicit ReactJsThreadInvoker(std::shared_ptr<facebook::react::CallInvoker> callInvoker)
      : callInvoker_(std::move(callInvoker)) {}

  void invokeAsync(JsThreadWork &&work) noexcept override {
    callInvoker_->invokeAsync(std::move(work));
  }

 private:
  std::shared_ptr<facebook::react::CallInvoker> callInvoker_;
};

} // namespace audioapi
