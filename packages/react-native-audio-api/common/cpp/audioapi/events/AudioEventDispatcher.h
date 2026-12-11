#pragma once

#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/AudioEventPayload.h>
#include <audioapi/utils/Macros.h>
#include <cstdint>
#include <memory>
#include <utility>

// Native code (nodes, recorder, platform system) depends on this interface, which knows nothing
// about the JS engine, so tests can inject a mock and a non-JS host can deliver the events its
// own way. The concrete registry is constructed only at platform bootstrap.

namespace audioapi {

class AudioEventProducer;

/// Delivers audio events to the listeners a registry holds; see `AudioEventHandlerRegistry`.
class AudioEventDispatcher {
 public:
  AudioEventDispatcher() = default;
  virtual ~AudioEventDispatcher() = default;

  DELETE_COPY_AND_MOVE(AudioEventDispatcher);

  virtual void unregisterHandler(AudioEvent eventName, uint64_t listenerId) = 0;

  virtual bool dispatchEvent(
      AudioEvent eventName,
      uint64_t listenerId,
      AudioEventPayload &&payload) noexcept = 0;

  /// Dispatches @p payload to every listener of @p eventName.
  bool broadcastEvent(AudioEvent eventName, AudioEventPayload &&payload) noexcept {
    return dispatchEvent(eventName, kBroadcastListenerId, std::move(payload));
  }

  /// @brief Creates a dispatch lane for one audio thread. Every owner of an audio
  /// thread needs its own — see AudioEventProducer for why sharing one corrupts the queue.
  virtual std::shared_ptr<AudioEventProducer> createAudioEventProducer() = 0;

  /// @param producer The calling audio thread's own producer, never one shared with
  /// another thread.
  virtual bool dispatchEventFromAudioThread(
      AudioEventProducer &producer,
      AudioEvent eventName,
      uint64_t listenerId,
      AudioEventPayload &&payload) noexcept = 0;
};

} // namespace audioapi
