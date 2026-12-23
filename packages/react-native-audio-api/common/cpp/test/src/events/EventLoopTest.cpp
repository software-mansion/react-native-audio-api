#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/events/AudioEventProducer.h>
#include <audioapi/events/EventLoop.h>
#include <gtest/gtest.h>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace audioapi {

namespace {

/// Keeps what is posted for the listeners' thread, in order, until a test runs it.
struct RecordingInvoker {
  using Handler = std::function<void()>;
  using Context = int;
  using Work = std::function<void(Context &)>;
  void invokeAsync(Work &&work) const {
    posted->push_back(std::move(work));
  }
  static void
  call(Context & /*context*/, const Handler &handler, const AudioEventPayload & /*unused*/) {
    handler();
  }

  std::shared_ptr<std::vector<Work>> posted;
};

// More producers than the queue's 8 preallocated blocks, so a producer that keeps its block
// after release() runs the supply out; fewer events than its 256 slots, so the test does not
// depend on the dispatch worker draining any of them.
constexpr int kMoreProducersThanPreallocatedBlocks = 64;

class EventLoopTest : public ::testing::Test {
 protected:
  /// Written under the loop's lock, so read it only after a call that takes that lock.
  std::shared_ptr<std::vector<RecordingInvoker::Work>> posted_ =
      std::make_shared<std::vector<RecordingInvoker::Work>>();
  std::shared_ptr<EventLoop<RecordingInvoker>> eventLoop_ =
      std::make_shared<EventLoop<RecordingInvoker>>(
          std::make_unique<RecordingInvoker>(RecordingInvoker{.posted = posted_}));

  bool dispatchFromAudioThread(AudioEventProducer &producer) {
    return eventLoop_->dispatchEventFromAudioThread(
        producer, AudioEvent::ENDED, kBroadcastListenerId, EmptyPayload{});
  }
};

} // namespace

// Posted before the call returns, so a promise settled next cannot overtake the event.
TEST_F(EventLoopTest, NonAudioEventIsPostedAtOnce) {
  EXPECT_TRUE(
      eventLoop_->dispatchEvent(AudioEvent::CONTEXT_ERROR, kBroadcastListenerId, EmptyPayload{}));

  EXPECT_EQ(posted_->size(), 1);
}

TEST_F(EventLoopTest, EventsAndWorkRunInTheOrderTheyWereSent) {
  std::vector<std::string> ran;
  eventLoop_->addListener(AudioEvent::ENDED, [&ran] { ran.emplace_back("audio event"); });
  eventLoop_->addListener(AudioEvent::STATE_CHANGE, [&ran] { ran.emplace_back("event"); });

  auto producer = eventLoop_->createAudioEventProducer();
  ASSERT_TRUE(dispatchFromAudioThread(*producer));
  eventLoop_->dispatchWork([&ran](int & /*context*/) { ran.emplace_back("work"); });
  eventLoop_->dispatchEvent(AudioEvent::STATE_CHANGE, kBroadcastListenerId, EmptyPayload{});

  int context = 0;
  for (const auto &work : *posted_) {
    work(context);
  }
  EXPECT_EQ(ran, (std::vector<std::string>{"audio event", "work", "event"}));
}

TEST_F(EventLoopTest, ReleasedProducerHandsItsBlocksToTheNextOne) {
  // Kept alive the way a closed context's nodes keep its producer alive.
  std::vector<std::shared_ptr<AudioEventProducer>> closedContextProducers;

  for (int i = 0; i < kMoreProducersThanPreallocatedBlocks; ++i) {
    auto producer = eventLoop_->createAudioEventProducer();
    ASSERT_TRUE(dispatchFromAudioThread(*producer)) << "context " << i;
    producer->release();
    closedContextProducers.push_back(producer);
  }
}

TEST_F(EventLoopTest, ReleasedProducerRefusesEvents) {
  auto producer = eventLoop_->createAudioEventProducer();
  producer->release();

  EXPECT_FALSE(dispatchFromAudioThread(*producer));
}

TEST_F(EventLoopTest, DestroyedContextReleasesItsProducer) {
  auto context = std::make_shared<OfflineAudioContext>(1, 128, 44100.0F, eventLoop_);
  auto producer = context->getAudioEventProducer();
  context.reset();

  EXPECT_FALSE(dispatchFromAudioThread(*producer));
}

} // namespace audioapi
