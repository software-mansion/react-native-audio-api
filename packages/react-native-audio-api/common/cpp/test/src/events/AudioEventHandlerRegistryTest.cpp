#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/events/AudioEventHandlerRegistry.h>
#include <audioapi/events/AudioEventProducer.h>
#include <audioapi/jsi/JsCallInvoker.h>
#include <gtest/gtest.h>
#include <atomic>
#include <memory>
#include <typeinfo>
#include <vector>

using namespace audioapi;

namespace {

/// Counts the hops to the JS thread and drops them.
class CountingJsInvoker : public JsCallInvoker {
 public:
  void invokeAsync(JsCall &&call) noexcept override {
    lastCallType = &call.target_type();
    ++callCount;
  }

  std::atomic<int> callCount{0};
  std::atomic<const std::type_info *> lastCallType{nullptr};
};

// More producers than the queue's 8 preallocated blocks, so a producer that keeps its block
// after release() runs the supply out; fewer events than its 256 slots, so the test does not
// depend on the dispatch worker draining any of them.
constexpr int kMoreProducersThanPreallocatedBlocks = 64;

class AudioEventHandlerRegistryTest : public ::testing::Test {
 protected:
  std::shared_ptr<CountingJsInvoker> jsInvoker_ = std::make_shared<CountingJsInvoker>();
  std::shared_ptr<AudioEventHandlerRegistry> registry_ =
      std::make_shared<AudioEventHandlerRegistry>(jsInvoker_);

  bool dispatchFromAudioThread(AudioEventProducer &producer) {
    return registry_->dispatchEventFromAudioThread(
        producer, AudioEvent::ENDED, kBroadcastListenerId, EmptyPayload{});
  }
};

} // namespace

// Queued for JS before the call returns, so a promise settled next cannot overtake the event.
TEST_F(AudioEventHandlerRegistryTest, NonAudioEventIsQueuedForJsAtOnce) {
  EXPECT_TRUE(
      registry_->dispatchEvent(AudioEvent::CONTEXT_ERROR, kBroadcastListenerId, EmptyPayload{}));

  EXPECT_EQ(jsInvoker_->callCount, 1);
}

TEST_F(AudioEventHandlerRegistryTest, AudioEventReachesJsBeforeALaterPromise) {
  auto producer = registry_->createAudioEventProducer();
  ASSERT_TRUE(dispatchFromAudioThread(*producer));

  auto promise = [](facebook::jsi::Runtime &) {
  };
  registry_->invokeAsync(promise);

  EXPECT_EQ(jsInvoker_->callCount, 2);
  EXPECT_EQ(*jsInvoker_->lastCallType.load(), typeid(promise));
}

TEST_F(AudioEventHandlerRegistryTest, ReleasedProducerHandsItsBlocksToTheNextOne) {
  // Kept alive the way a closed context's nodes keep its producer alive.
  std::vector<std::shared_ptr<AudioEventProducer>> closedContextProducers;

  for (int i = 0; i < kMoreProducersThanPreallocatedBlocks; ++i) {
    auto producer = registry_->createAudioEventProducer();
    ASSERT_TRUE(dispatchFromAudioThread(*producer)) << "context " << i;
    producer->release();
    closedContextProducers.push_back(producer);
  }
}

TEST_F(AudioEventHandlerRegistryTest, ReleasedProducerRefusesEvents) {
  auto producer = registry_->createAudioEventProducer();
  producer->release();

  EXPECT_FALSE(dispatchFromAudioThread(*producer));
}

TEST_F(AudioEventHandlerRegistryTest, DestroyedContextReleasesItsProducer) {
  auto context = std::make_shared<OfflineAudioContext>(1, 128, 44100.0F, registry_);
  auto producer = context->getAudioEventProducer();
  context.reset();

  EXPECT_FALSE(dispatchFromAudioThread(*producer));
}
