#pragma once

#include <audioapi/events/EventLoop.h>
#include <audioapi/jsi/utils/RuntimeBound.h>
#include <audioapi/utils/Macros.h>
#include <jsi/jsi.h>
#include <functional>

namespace audioapi {

/// How an event loop reaches JS: each host implements `invokeAsync()` over its own way to the JS
/// thread; calling a listener there, with the payload turned into a JS object, is the same for all.
/// Handlers are `RuntimeBound`: once their runtime is gone they are empty, and an event still in
/// flight reaches nothing.
class JsInvoker {
 public:
  using Handler = RuntimeBound<facebook::jsi::Function>;
  using Context = facebook::jsi::Runtime;
  using Work = std::function<void(Context &)>;

  JsInvoker() = default;
  virtual ~JsInvoker() = default;
  DELETE_COPY_AND_MOVE(JsInvoker);

  /// @note Must keep what `EventLoopInvoker` asks of it. The event loop can outlive the runtime, so
  /// must the invoker: work sent after that is dropped.
  virtual void invokeAsync(Work &&work) noexcept = 0;

  static void
  call(facebook::jsi::Runtime &runtime, const Handler &handler, const AudioEventPayload &payload);
};

/// The event loop JS listeners are added to. Promises settle through its `dispatchWork()`, not the
/// host's call invoker: sent past the event loop, they could overtake an event sent before them.
using JsEventLoop = EventLoop<JsInvoker>;

} // namespace audioapi
