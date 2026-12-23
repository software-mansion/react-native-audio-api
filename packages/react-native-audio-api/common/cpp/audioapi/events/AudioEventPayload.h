#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <variant>

namespace audioapi {

// broadcast sentinel — listenerId 0 means dispatch to all of the event's listeners.
static constexpr uint64_t kBroadcastListenerId = 0;

struct EmptyPayload {};

struct DoubleValuePayload {
  double value;
};

struct BoolValuePayload {
  bool value;
};

struct InterruptionPayload {
  std::string type;
  bool shouldResume;
  std::string source;
};

/// One string property, named @p name.
struct StringPayload {
  std::string name;
  std::string reason;
};

struct BufferEndedPayload {
  size_t bufferId;
  bool isLastBufferInQueue;
};

struct AudioReadyPayload {
  std::shared_ptr<AudioBuffer> buffer;
  int numFrames;
  double when;
};

using AudioEventPayload = std::variant<
    EmptyPayload,
    DoubleValuePayload,
    BoolValuePayload,
    InterruptionPayload,
    StringPayload,
    BufferEndedPayload,
    AudioReadyPayload>;

} // namespace audioapi
