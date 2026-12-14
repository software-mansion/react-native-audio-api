#pragma once

#include <audioapi/utils/Macros.h>
#include <jsi/jsi.h>

#include <functional>

namespace audioapi {

using JsCall = std::function<void(facebook::jsi::Runtime &)>;

/// @brief Runs work on a JS runtime's thread. Supplied by the host: React Native wraps its
/// `CallInvoker` (`react/RNCallInvoker.h`).
///
/// Work may never run, for example when its runtime is torn down first, and is then destroyed on
/// any thread. So it must hold no JS value directly; keep them in `RuntimeBound`.
class JsCallInvoker {
 public:
  JsCallInvoker() = default;
  virtual ~JsCallInvoker() = default;
  DELETE_COPY_AND_MOVE(JsCallInvoker);

  /// @brief Queues @p call for the JS thread and returns at once. Callable from any thread.
  /// @note Work queued from one thread must run in the order it was queued: a promise resolution
  /// and the `statechange` dispatched after it rely on that.
  virtual void invokeAsync(JsCall &&call) noexcept = 0;
};

} // namespace audioapi
