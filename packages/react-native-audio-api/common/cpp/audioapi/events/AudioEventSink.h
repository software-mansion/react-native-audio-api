#pragma once

#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/AudioEventPayload.h>

namespace audioapi {

/// @brief Where an app-wide component broadcasts its events, without knowing who receives them.
class AudioEventSink {
 public:
  virtual ~AudioEventSink() = default;

  /// @return Whether a receiver took the event.
  virtual bool broadcastEvent(AudioEvent eventName, AudioEventPayload &&payload) noexcept = 0;
};

} // namespace audioapi
