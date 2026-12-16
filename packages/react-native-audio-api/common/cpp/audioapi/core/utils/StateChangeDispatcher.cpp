#include <audioapi/core/types/EnumParser.h>
#include <audioapi/core/utils/StateChangeDispatcher.h>
#include <audioapi/events/AudioEventPayload.h>

#include <memory>

namespace audioapi {

StateChangeDispatcher::StateChangeDispatcher(
    const std::shared_ptr<EventDispatcher> &eventDispatcher)
    : stateChangeEvent_(eventDispatcher) {}

void StateChangeDispatcher::assignCallbackId(uint64_t callbackId) noexcept {
  stateChangeEvent_.assignCallbackId(callbackId);
}

void StateChangeDispatcher::dispatch(ContextState state) {
  if (lastDispatchedState_.exchange(state, std::memory_order_acq_rel) == state) {
    return;
  }

  stateChangeEvent_.dispatch(
      StringPayload{.name = "state", .reason = enum_parser::contextStateToString(state)});
}

} // namespace audioapi
