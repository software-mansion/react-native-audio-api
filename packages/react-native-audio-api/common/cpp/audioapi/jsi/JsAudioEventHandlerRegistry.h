#pragma once

#include <audioapi/events/AudioEventHandlerRegistry.h>
#include <audioapi/jsi/JsThreadInvoker.h>
#include <audioapi/jsi/RuntimeBound.h>
#include <jsi/jsi.h>
#include <memory>

namespace audioapi {

/// Calls JS functions for events: posts to the JS thread, turns the payload into a JS object and
/// calls the listener. It holds no runtime, so the registry can outlive one; its handlers are
/// `RuntimeBound`: once their runtime is gone they are empty, and an event still in flight
/// reaches nothing.
class JsEventInvoker {
 public:
  using Handler = RuntimeBound<facebook::jsi::Function>;
  using Context = facebook::jsi::Runtime;

  explicit JsEventInvoker(std::shared_ptr<JsThreadInvoker> jsInvoker);

  void post(JsThreadWork &&work) const;

  static void
  call(facebook::jsi::Runtime &runtime, const Handler &handler, const AudioEventPayload &payload);

 private:
  std::shared_ptr<JsThreadInvoker> jsInvoker_;
};

/// The registry JS listeners are added to.
using JsAudioEventHandlerRegistry = AudioEventHandlerRegistry<JsEventInvoker>;

} // namespace audioapi
