#pragma once

#include <audioapi/events/EventDispatcher.h>

#include <functional>
#include <memory>
#include <utility>

/// Hands every dispatched event to `onDispatch`.
class FakeEventDispatcher : public audioapi::EventDispatcher {
 public:
  std::function<void(audioapi::AudioEvent, audioapi::AudioEventPayload)> onDispatch;

  void removeListener(audioapi::AudioEvent eventName, uint64_t listenerId) override {}

  bool dispatchEvent(
      audioapi::AudioEvent eventName,
      uint64_t listenerId,
      audioapi::AudioEventPayload &&payload) noexcept override {
    if (onDispatch) {
      onDispatch(eventName, std::move(payload));
    }
    return true;
  }

  std::shared_ptr<audioapi::AudioEventProducer> createAudioEventProducer() override {
    return nullptr;
  }

  bool dispatchEventFromAudioThread(
      audioapi::AudioEventProducer &producer,
      audioapi::AudioEvent eventName,
      uint64_t listenerId,
      audioapi::AudioEventPayload &&payload) noexcept override {
    return dispatchEvent(eventName, listenerId, std::move(payload));
  }
};
