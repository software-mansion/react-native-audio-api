#pragma once

#include <audioapi/events/IAudioEventHandlerRegistry.h>

#include <functional>
#include <memory>
#include <utility>

/// Hands every dispatched event to `onDispatch`; registers no JS handlers.
class FakeAudioEventRegistry : public audioapi::IAudioEventHandlerRegistry {
 public:
  std::function<void(audioapi::AudioEvent, audioapi::AudioEventPayload)> onDispatch;

  uint64_t registerHandler(
      audioapi::AudioEvent eventName,
      audioapi::RuntimeBound<facebook::jsi::Function> handler) override {
    return 0;
  }

  void unregisterHandler(audioapi::AudioEvent eventName, uint64_t listenerId) override {}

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
