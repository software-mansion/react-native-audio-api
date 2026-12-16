#include <audioapi/HostObjects/utils/JsEnumParser.h>
#include <audioapi/events/AudioEventPayload.h>
#include <audioapi/utils/events/StateChangeDispatcher.h>

#include <memory>

namespace audioapi {

StateChangeDispatcher::StateChangeDispatcher(
    const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry)
    : stateChangeEvent_(audioEventHandlerRegistry) {}

void StateChangeDispatcher::assignCallbackId(uint64_t callbackId) noexcept {
  stateChangeEvent_.assignCallbackId(callbackId);
}

void StateChangeDispatcher::dispatch(ContextState state) {
  if (lastDispatchedState_.exchange(state, std::memory_order_acq_rel) == state) {
    return;
  }

  stateChangeEvent_.dispatch(
      StringPayload{.name = "state", .reason = js_enum_parser::contextStateToString(state)});
}

} // namespace audioapi
