#pragma once

#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/AudioEventPayload.h>
#include <audioapi/events/AudioEventProducer.h>
#include <audioapi/events/EventDispatcher.h>
#include <gmock/gmock.h>
#include <memory>

namespace audioapi::test {

class MockEventDispatcher : public EventDispatcher {
 public:
  MOCK_METHOD(void, removeListener, (AudioEvent eventName, uint64_t listenerId), (override));
  MOCK_METHOD(
      bool,
      dispatchEvent,
      (AudioEvent eventName, uint64_t listenerId, AudioEventPayload &&payload),
      (noexcept, override));
  MOCK_METHOD(
      bool,
      dispatchEventFromAudioThread,
      (AudioEventProducer & producer,
       AudioEvent eventName,
       uint64_t listenerId,
       AudioEventPayload &&payload),
      (noexcept, override));

  /// Real producers, not mocked: the expectations above never touch the token, but callers
  /// refuse to dispatch from the audio thread without one.
  std::shared_ptr<AudioEventProducer> createAudioEventProducer() override {
    return std::make_shared<AudioEventProducer>(producerQueue_);
  }

 private:
  /// Only ever a binding target for the producers handed out above; nothing is enqueued.
  moodycamel::ConcurrentQueue<int> producerQueue_;
};

} // namespace audioapi::test
