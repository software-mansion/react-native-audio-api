#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/DeferredEventQueue.hpp>
#include <audioapi/utils/AudioBuffer.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <test/src/MockAudioEventHandlerRegistry.h>
#include <memory>
#include <vector>

using namespace audioapi;

// NOLINTBEGIN

static constexpr int SAMPLE_RATE = 44100;
static constexpr int RENDER_QUANTUM = 128;
static constexpr double RENDER_QUANTUM_TIME = static_cast<double>(RENDER_QUANTUM) / SAMPLE_RATE;

class AudioScheduledSourceTest : public ::testing::Test {
 protected:
  std::shared_ptr<MockAudioEventHandlerRegistry> eventRegistry;
  std::shared_ptr<OfflineAudioContext> context;
  std::shared_ptr<AudioDestinationNode> destination;
  static constexpr int sampleRate = 44100;

  void SetUp() override {
    eventRegistry = std::make_shared<MockAudioEventHandlerRegistry>();
    context = std::make_shared<OfflineAudioContext>(2, 5 * sampleRate, sampleRate, eventRegistry);
    destination = std::make_shared<AudioDestinationNode>(context);
    context->initialize(destination.get());
  }
};

class TestableAudioScheduledSourceNode : public AudioScheduledSourceNode {
 public:
  explicit TestableAudioScheduledSourceNode(std::shared_ptr<BaseAudioContext> context)
      : AudioScheduledSourceNode(context) {}

  void updatePlaybackInfo(
      const std::shared_ptr<DSPAudioBuffer> &processingBuffer,
      int framesToProcess,
      size_t &startOffset,
      size_t &nonSilentFramesToProcess,
      float sampleRate,
      size_t currentSampleFrame) {
    AudioScheduledSourceNode::updatePlaybackInfo(
        processingBuffer,
        framesToProcess,
        startOffset,
        nonSilentFramesToProcess,
        sampleRate,
        currentSampleFrame);
  }

  void processNode(int) override {}

  PlaybackState getPlaybackState() const {
    return playbackState_;
  }

  void playFrames(int frames) {
    if (std::shared_ptr<BaseAudioContext> context = context_.lock()) {
      size_t startOffset = 0;
      size_t nonSilentFramesToProcess = 0;
      auto processingBuffer =
          std::make_shared<DSPAudioBuffer>(128, 2, static_cast<float>(SAMPLE_RATE));
      updatePlaybackInfo(
          processingBuffer,
          frames,
          startOffset,
          nonSilentFramesToProcess,
          context->getSampleRate(),
          context->getCurrentSampleFrame());
      context->processGraph(processingBuffer.get(), frames);
    }
  }
};

TEST_F(AudioScheduledSourceTest, IsUnscheduledStateSetCorrectly) {
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::UNSCHEDULED);

  sourceNode.start(RENDER_QUANTUM_TIME);
  EXPECT_NE(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::UNSCHEDULED);
}

TEST_F(AudioScheduledSourceTest, IsScheduledStateSetCorrectly) {
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.start(RENDER_QUANTUM_TIME);
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::SCHEDULED);

  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::SCHEDULED);

  sourceNode.playFrames(1);
  EXPECT_NE(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::SCHEDULED);
}

TEST_F(AudioScheduledSourceTest, IsPlayingStateSetCorrectly) {
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.start(0);
  sourceNode.stop(RENDER_QUANTUM_TIME);

  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PLAYING);

  sourceNode.playFrames(1);
  EXPECT_NE(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PLAYING);
}

TEST_F(AudioScheduledSourceTest, IsStopScheduledStateSetCorrectly) {
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.start(0);
  sourceNode.stop(RENDER_QUANTUM_TIME);
  sourceNode.playFrames(1); // start playing
  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::STOP_SCHEDULED);

  sourceNode.playFrames(1);
  EXPECT_NE(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::STOP_SCHEDULED);
}

TEST_F(AudioScheduledSourceTest, IsFinishedStateSetCorrectly) {
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.start(0);
  sourceNode.stop(RENDER_QUANTUM_TIME);
  sourceNode.playFrames(1); // start playing

  sourceNode.playFrames(RENDER_QUANTUM);
  sourceNode.playFrames(1);
  EXPECT_TRUE(sourceNode.isFinished());
}

TEST_F(AudioScheduledSourceTest, PauseSuspendsPlaybackUntilResumed) {
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.start(0);
  sourceNode.playFrames(RENDER_QUANTUM);
  ASSERT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PLAYING);

  sourceNode.pause();
  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PAUSED);
  EXPECT_FALSE(sourceNode.hasEnded());

  sourceNode.resume(0);
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::SCHEDULED);
  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PLAYING);
}

TEST_F(AudioScheduledSourceTest, PauseLeavesANodeThatWasNeverStartedAlone) {
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.pause();
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::UNSCHEDULED);
}

/// The stop time lies mid-quantum so that frame rounding cannot move it across
/// a quantum boundary.
TEST_F(AudioScheduledSourceTest, PausedNodeFinishesAtItsStopTime) {
  for (const bool isResumeRequestedAfterStopTime : {false, true}) {
    SCOPED_TRACE(isResumeRequestedAfterStopTime ? "resume() later than the stop" : "no resume()");
    auto sourceNode = TestableAudioScheduledSourceNode(context);
    sourceNode.start(0);
    sourceNode.playFrames(RENDER_QUANTUM);

    // Both cases share the context clock, so times are relative to it.
    const double now = context->getCurrentTime();
    sourceNode.pause();
    sourceNode.stop(now + 2.5 * RENDER_QUANTUM_TIME);
    if (isResumeRequestedAfterStopTime) {
      sourceNode.resume(now + 4 * RENDER_QUANTUM_TIME);
    }

    sourceNode.playFrames(RENDER_QUANTUM);
    sourceNode.playFrames(RENDER_QUANTUM);
    EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PAUSED);
    EXPECT_FALSE(sourceNode.hasEnded());

    sourceNode.playFrames(RENDER_QUANTUM); // the quantum holding the stop time
    EXPECT_TRUE(sourceNode.isFinished());
    EXPECT_TRUE(sourceNode.hasEnded());
  }
}

TEST_F(AudioScheduledSourceTest, ResumedNodeKeepsItsStopTime) {
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.start(0);
  sourceNode.stop(3.5 * RENDER_QUANTUM_TIME);
  sourceNode.playFrames(RENDER_QUANTUM);

  sourceNode.pause();
  sourceNode.resume(0);
  sourceNode.playFrames(RENDER_QUANTUM);
  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PLAYING);

  sourceNode.playFrames(RENDER_QUANTUM); // the quantum holding the stop time
  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_TRUE(sourceNode.isFinished());
}

TEST_F(AudioScheduledSourceTest, StopOnFinishedNodeDoesNotEndItAgain) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 43;
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.assignOnEndedCallbackId(ENDED_CALLBACK_ID);

  sourceNode.start(2 * RENDER_QUANTUM_TIME);
  sourceNode.stop(RENDER_QUANTUM_TIME);
  ASSERT_TRUE(sourceNode.isFinished());
  sourceNode.stop(0); // if honoured, its ended would be due at once

  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .Times(0);
  sourceNode.playFrames(RENDER_QUANTUM); // context time is still before the first stop time

  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));
  sourceNode.playFrames(RENDER_QUANTUM);

  EXPECT_CALL(*eventRegistry, unregisterHandler(AudioEvent::ENDED, ENDED_CALLBACK_ID)).Times(1);
}

TEST_F(AudioScheduledSourceTest, StopBeforeStartFiresEndedWhenContextTimeReachesStopTime) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 42;
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.assignOnEndedCallbackId(ENDED_CALLBACK_ID);

  sourceNode.start(2 * RENDER_QUANTUM_TIME);
  sourceNode.stop(RENDER_QUANTUM_TIME);
  EXPECT_TRUE(sourceNode.isFinished());
  EXPECT_TRUE(sourceNode.hasEnded()) << "the node never plays, so it has ended already";

  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .Times(0);
  sourceNode.playFrames(RENDER_QUANTUM); // context time is still before the stop time

  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));
  sourceNode.playFrames(RENDER_QUANTUM); // context time reaches the stop time

  EXPECT_CALL(*eventRegistry, unregisterHandler(AudioEvent::ENDED, ENDED_CALLBACK_ID)).Times(1);
}

TEST_F(AudioScheduledSourceTest, DeferredEndedEventsFireInDueTimeOrderNotInsertionOrder) {
  static constexpr uint64_t LATE_CALLBACK_ID = 43;
  static constexpr uint64_t EARLY_CALLBACK_ID = 44;

  auto lateNode = TestableAudioScheduledSourceNode(context);
  lateNode.assignOnEndedCallbackId(LATE_CALLBACK_ID);
  lateNode.start(3 * RENDER_QUANTUM_TIME);
  lateNode.stop(2 * RENDER_QUANTUM_TIME);

  // Deferred after the later one, so insertion order is the reverse of due-time order.
  auto earlyNode = TestableAudioScheduledSourceNode(context);
  earlyNode.assignOnEndedCallbackId(EARLY_CALLBACK_ID);
  earlyNode.start(2 * RENDER_QUANTUM_TIME);
  earlyNode.stop(RENDER_QUANTUM_TIME);

  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, testing::_, testing::_))
      .Times(0);
  lateNode.playFrames(RENDER_QUANTUM); // context time is still 0

  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, LATE_CALLBACK_ID, testing::_))
      .Times(0);
  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, EARLY_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));
  lateNode.playFrames(RENDER_QUANTUM); // context time reaches the earlier stop time

  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, LATE_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));
  lateNode.playFrames(RENDER_QUANTUM); // context time reaches the later stop time

  EXPECT_CALL(*eventRegistry, unregisterHandler(AudioEvent::ENDED, testing::_))
      .Times(testing::AnyNumber());
}

TEST_F(AudioScheduledSourceTest, DeferredEndedEventsDueInTheSameQuantumFireInDueTimeOrder) {
  static constexpr uint64_t LATER_CALLBACK_ID = 45;
  static constexpr uint64_t SOONER_CALLBACK_ID = 46;

  // Both due times land inside the first rendered quantum, so a single sweep
  // dispatches both and the sweep order is observable.
  auto laterNode = TestableAudioScheduledSourceNode(context);
  laterNode.assignOnEndedCallbackId(LATER_CALLBACK_ID);
  laterNode.start(0.75 * RENDER_QUANTUM_TIME);
  laterNode.stop(0.5 * RENDER_QUANTUM_TIME);

  auto soonerNode = TestableAudioScheduledSourceNode(context);
  soonerNode.assignOnEndedCallbackId(SOONER_CALLBACK_ID);
  soonerNode.start(0.5 * RENDER_QUANTUM_TIME);
  soonerNode.stop(0.25 * RENDER_QUANTUM_TIME);

  laterNode.playFrames(RENDER_QUANTUM); // context time is still 0, nothing is due

  testing::Sequence dueTimeOrder;
  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, SOONER_CALLBACK_ID, testing::_))
      .InSequence(dueTimeOrder)
      .WillOnce(testing::Return(true));
  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, LATER_CALLBACK_ID, testing::_))
      .InSequence(dueTimeOrder)
      .WillOnce(testing::Return(true));
  laterNode.playFrames(RENDER_QUANTUM); // both due times have passed

  EXPECT_CALL(*eventRegistry, unregisterHandler(AudioEvent::ENDED, testing::_))
      .Times(testing::AnyNumber());
}

TEST_F(AudioScheduledSourceTest, EveryNodeStoppedBeforeStartFiresEndedWhenTheDeferredQueueIsFull) {
  static constexpr size_t NODE_COUNT = DeferredEventQueue::MAX_PENDING_EVENTS + 1;
  static constexpr uint64_t FIRST_CALLBACK_ID = 100;

  // An onended may fire inside stop() or at its due time, but it must fire.
  size_t endedCount = 0;
  EXPECT_CALL(
      *eventRegistry,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, testing::_, testing::_))
      .WillRepeatedly([&endedCount](auto &&...) {
        ++endedCount;
        return true;
      });

  std::vector<std::unique_ptr<TestableAudioScheduledSourceNode>> nodes;
  for (size_t i = 0; i < NODE_COUNT; ++i) {
    auto node = std::make_unique<TestableAudioScheduledSourceNode>(context);
    node->assignOnEndedCallbackId(FIRST_CALLBACK_ID + i);
    node->start(2 * RENDER_QUANTUM_TIME);
    nodes.push_back(std::move(node));
  }
  // Stopped before start, in one go: each stop() defers its node's onended.
  for (auto &node : nodes) {
    node->stop(RENDER_QUANTUM_TIME);
  }
  for (int quantum = 0; quantum < 3; ++quantum) {
    nodes.front()->playFrames(RENDER_QUANTUM); // past the stop time
  }
  EXPECT_EQ(endedCount, NODE_COUNT) << "every node stopped before its start must fire onended";

  EXPECT_CALL(*eventRegistry, unregisterHandler(AudioEvent::ENDED, testing::_))
      .Times(testing::AnyNumber());
}

// NOLINTEND
