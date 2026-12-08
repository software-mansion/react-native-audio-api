#pragma once

#include <audioapi/utils/Macros.h>
#include <jsi/jsi.h>

#include <functional>

namespace audioapi {

/// Work for a JS runtime's thread, handed the runtime it runs on.
using JsThreadWork = std::function<void(facebook::jsi::Runtime &)>;

/// @brief Runs work on a JS runtime's thread. Supplied by the host: React Native wraps its
/// `CallInvoker` (`react-native/ReactJsThreadInvoker.h`), nitro-ui its Nitro `Dispatcher`.
///
/// Outlives its runtime: the event registries, pending promises and audio-thread callbacks keep
/// queueing work after teardown, so once the runtime is gone `invokeAsync` must stay callable and
/// drop the work (React Native's call invokers do, behind a `weak_ptr` to their scheduler).
/// Work may never run, for example when its runtime is torn down first, and is then destroyed on
/// any thread. So it must hold no JS value directly; keep them in `RuntimeBound`.
class IJsThreadInvoker {
 public:
  IJsThreadInvoker() = default;
  virtual ~IJsThreadInvoker() = default;
  DELETE_COPY_AND_MOVE(IJsThreadInvoker);

  /// @brief Queues @p work for the JS thread and returns at once. Callable from any thread.
  /// @note Work queued from one thread must run in the order it was queued: a promise resolution
  /// and the `statechange` dispatched after it rely on that.
  virtual void invokeAsync(JsThreadWork &&work) noexcept = 0;
};

} // namespace audioapi
