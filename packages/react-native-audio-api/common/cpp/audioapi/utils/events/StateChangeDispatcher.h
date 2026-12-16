#pragma once

#include <audioapi/core/types/ContextState.h>
#include <audioapi/events/EventCaller.hpp>

#include <atomic>
#include <cstdint>
#include <memory>

namespace audioapi {

/// @brief Fires a context's `statechange`, skipping a state JS was already told about. Callable
/// from any thread but the audio thread.
class StateChangeDispatcher {
 public:
  explicit StateChangeDispatcher(
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry);

  void assignCallbackId(uint64_t callbackId) noexcept;

  void dispatch(ContextState state);

 private:
  EventCaller<AudioEvent::STATE_CHANGE> stateChangeEvent_;
  /// Contexts start suspended, which JS knows without an event.
  std::atomic<ContextState> lastDispatchedState_{ContextState::SUSPENDED};
};

} // namespace audioapi
