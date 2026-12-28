#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/sources/ConstantSourceNode.h>
#include <audioapi/core/sources/OscillatorNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/events/AudioEvent.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/RenderQuantumTestUtils.h>
#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace audioapi {

// NOLINTBEGIN

static constexpr int SAMPLE_RATE = 44100;
static constexpr int RENDER_QUANTUM = 128;
static constexpr double RENDER_QUANTUM_TIME = static_cast<double>(RENDER_QUANTUM) / SAMPLE_RATE;

class AudioScheduledSourceTest : public ::testing::Test {
 protected:
  std::shared_ptr<test::MockEventDispatcher> eventDispatcher;
  std::shared_ptr<OfflineAudioContext> context;
  std::shared_ptr<AudioDestinationNode> destination;
  static constexpr int sampleRate = 44100;

  void SetUp() override {
    eventDispatcher = std::make_shared<test::MockEventDispatcher>();
    context = std::make_shared<OfflineAudioContext>(2, 5 * sampleRate, sampleRate, eventDispatcher);
    destination = std::make_shared<AudioDestinationNode>(context->getSampleRate());
  }
};

class TestableAudioScheduledSourceNode : public AudioScheduledSourceNode {
 public:
  explicit TestableAudioScheduledSourceNode(const std::shared_ptr<BaseAudioContext> &context)
      : AudioScheduledSourceNode(context), testContext_(*context) {}

  using AudioScheduledSourceNode::updatePlaybackInfo;

  void processNode(const RenderQuantum & /*quantum*/) override {}

  PlaybackState getPlaybackState() const {
    return playbackState_;
  }

  void playFrames(int frames) {
    size_t startOffset = 0;
    size_t nonSilentFramesToProcess = 0;
    auto processingBuffer =
        std::make_shared<DSPAudioBuffer>(128, 2, static_cast<float>(SAMPLE_RATE));
    updatePlaybackInfo(
        testContext_.getCurrentSampleFrame(),
        processingBuffer,
        frames,
        startOffset,
        nonSilentFramesToProcess);
    testContext_.processGraph(processingBuffer.get(), frames);
  }

  /// One quantum of a node that no consumer pulls: the graph ticks it instead of rendering it.
  void skipFrames(int frames) {
    advanceWithoutRender(test::nextQuantumOf(testContext_, frames));
    auto renderBuffer = std::make_shared<DSPAudioBuffer>(128, 2, static_cast<float>(SAMPLE_RATE));
    testContext_.processGraph(renderBuffer.get(), frames);
  }

 private:
  BaseAudioContext &testContext_;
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

/// Params belong to the context's timeline, so they run before the source starts.
TEST_F(AudioScheduledSourceTest, OnlyParamsRunBeforeTheStartFrame) {
  constexpr size_t START = 3 * RENDER_QUANTUM + 50;
  constexpr float NEW_VALUE = 0.5f;
  const auto expectSilenceThenSound = [&](std::unique_ptr<AudioScheduledSourceNode> source,
                                          AudioParam &param) {
    param.setValueAtTime(NEW_VALUE, RENDER_QUANTUM_TIME);
    source->start(static_cast<double>(START) / SAMPLE_RATE);
    auto graph = context->getGraph();
    auto *output = graph->addNode(std::make_unique<AudioDestinationNode>(context->getSampleRate()));
    ASSERT_TRUE(graph->addEdge(graph->addNode(std::move(source)), output).is_ok());

    DSPAudioBuffer rendered(RENDER_QUANTUM, 1, SAMPLE_RATE);
    for (size_t firstFrame = 0; firstFrame < START + RENDER_QUANTUM; firstFrame += RENDER_QUANTUM) {
      context->processGraph(&rendered, RENDER_QUANTUM);
      EXPECT_EQ(param.getValue() == NEW_VALUE, firstFrame > 0) << "quantum at " << firstFrame;
      for (size_t i = 0; i < RENDER_QUANTUM; ++i) {
        // A sine starts at 0, so its first audible frame is the next one.
        if (firstFrame + i != START) {
          ASSERT_EQ(rendered.getChannel(0)->span()[i] != 0.0f, firstFrame + i > START)
              << "frame " << firstFrame + i;
        }
      }
    }
  };

  {
    SCOPED_TRACE("oscillator");
    auto oscillator = std::make_unique<OscillatorNode>(context, OscillatorOptions());
    auto &frequency = *oscillator->getFrequencyParam();
    expectSilenceThenSound(std::move(oscillator), frequency);
  }
  SetUp();
  {
    SCOPED_TRACE("constant source");
    auto constantSource = std::make_unique<ConstantSourceNode>(context, ConstantSourceOptions());
    auto &offset = *constantSource->getOffsetParam();
    expectSilenceThenSound(std::move(constantSource), offset);
  }
}

/// The stop frame itself is silent, also when the source starts in the same quantum.
TEST_F(AudioScheduledSourceTest, PlaysFromTheStartFrameUpToTheStopFrame) {
  constexpr size_t START = 10;
  for (const size_t stop : {size_t{11}, size_t{50}, size_t{127}, size_t{128}, size_t{178}}) {
    SCOPED_TRACE(stop);
    auto sourceNode = TestableAudioScheduledSourceNode(context);
    sourceNode.start(static_cast<double>(START) / SAMPLE_RATE);
    sourceNode.stop(static_cast<double>(stop) / SAMPLE_RATE);

    for (size_t firstFrame = 0; firstFrame < stop; firstFrame += RENDER_QUANTUM) {
      auto buffer = std::make_shared<DSPAudioBuffer>(RENDER_QUANTUM, 1, SAMPLE_RATE);
      auto samples = buffer->getChannel(0)->span();
      std::ranges::fill(samples, 1.0f);
      size_t offset = 0;
      size_t length = 0;
      sourceNode.updatePlaybackInfo(firstFrame, buffer, RENDER_QUANTUM, offset, length);

      for (size_t i = 0; i < samples.size(); ++i) {
        const size_t frame = firstFrame + i;
        const bool shouldPlay = frame >= START && frame < stop;
        EXPECT_EQ(i >= offset && i < offset + length, shouldPlay) << "frame " << frame;
        EXPECT_EQ(samples[i], shouldPlay ? 1.0f : 0.0f) << "frame " << frame;
      }
    }
  }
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

  sourceNode.resume(0, context->getCurrentTime());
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
      sourceNode.resume(now + 4 * RENDER_QUANTUM_TIME, context->getCurrentTime());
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
  sourceNode.resume(0, context->getCurrentTime());
  sourceNode.playFrames(RENDER_QUANTUM);
  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PLAYING);

  sourceNode.playFrames(RENDER_QUANTUM); // the quantum holding the stop time
  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_TRUE(sourceNode.isFinished());
}

TEST_F(AudioScheduledSourceTest, StopBeforeStartEndsTheNodeWhenContextTimeReachesStopTime) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 42;
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.assignOnEndedCallbackId(ENDED_CALLBACK_ID);

  sourceNode.start(2 * RENDER_QUANTUM_TIME);
  sourceNode.stop(RENDER_QUANTUM_TIME);
  EXPECT_FALSE(sourceNode.isFinished());
  EXPECT_FALSE(sourceNode.hasEnded());

  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .Times(0);
  sourceNode.playFrames(RENDER_QUANTUM); // context time is still before the stop time
  EXPECT_FALSE(sourceNode.hasEnded());

  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));
  sourceNode.playFrames(RENDER_QUANTUM); // the quantum holding the stop time
  EXPECT_TRUE(sourceNode.isFinished());
  EXPECT_TRUE(sourceNode.hasEnded());

  sourceNode.playFrames(RENDER_QUANTUM); // the start time: the node must not play or end again
  EXPECT_TRUE(sourceNode.isFinished());

  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID)).Times(1);
}

/// A node nobody pulls is never rendered, so it has to reach its stop time through
/// advanceWithoutRender(). The stop time lies mid-quantum so that frame rounding cannot move it
/// across a quantum boundary.
TEST_F(AudioScheduledSourceTest, StopBeforeStartEndsAnUnpulledNodeOnceItsStopTimeHasPassed) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 47;
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.assignOnEndedCallbackId(ENDED_CALLBACK_ID);

  sourceNode.start(3 * RENDER_QUANTUM_TIME);
  sourceNode.stop(1.5 * RENDER_QUANTUM_TIME);

  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .Times(0);
  sourceNode.skipFrames(RENDER_QUANTUM);
  sourceNode.skipFrames(RENDER_QUANTUM); // the quantum holding the stop time
  EXPECT_FALSE(sourceNode.isFinished());

  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));
  sourceNode.skipFrames(RENDER_QUANTUM); // the first quantum that starts after the stop time
  EXPECT_TRUE(sourceNode.isFinished());
  EXPECT_TRUE(sourceNode.hasEnded());

  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID)).Times(1);
}

/// JS `stop()` passes 0, a stop time that has always passed already.
TEST_F(AudioScheduledSourceTest, StopAtTimeZeroEndsAPlayingNodeInTheNextQuantum) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 48;
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.assignOnEndedCallbackId(ENDED_CALLBACK_ID);

  sourceNode.start(0);
  sourceNode.playFrames(RENDER_QUANTUM);
  ASSERT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PLAYING);

  sourceNode.stop(0);
  EXPECT_FALSE(sourceNode.hasEnded());

  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));
  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_TRUE(sourceNode.isFinished());
  EXPECT_TRUE(sourceNode.hasEnded());

  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID)).Times(1);
}

/// Spec: of several stop() calls, the last one made before the node has stopped applies.
TEST_F(AudioScheduledSourceTest, LaterStopReplacesTheStopTimeUntilTheNodeHasFinished) {
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.start(0);
  sourceNode.stop(10.5 * RENDER_QUANTUM_TIME);
  sourceNode.playFrames(RENDER_QUANTUM);
  ASSERT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PLAYING);

  sourceNode.stop(1.5 * RENDER_QUANTUM_TIME);
  sourceNode.playFrames(RENDER_QUANTUM); // the quantum holding the new stop time
  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_TRUE(sourceNode.isFinished());
}

TEST_F(AudioScheduledSourceTest, StopOnFinishedNodeDoesNotEndItAgain) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 43;
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.assignOnEndedCallbackId(ENDED_CALLBACK_ID);

  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));

  sourceNode.start(0);
  sourceNode.stop(0);
  sourceNode.playFrames(RENDER_QUANTUM);
  ASSERT_TRUE(sourceNode.isFinished());

  sourceNode.stop(context->getCurrentTime() + 0.5 * RENDER_QUANTUM_TIME);
  sourceNode.playFrames(RENDER_QUANTUM);
  sourceNode.playFrames(RENDER_QUANTUM);

  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID)).Times(1);
}

TEST_F(AudioScheduledSourceTest, LaterStopReplacesAnEarlierStopThatPrecededTheStart) {
  auto sourceNode = TestableAudioScheduledSourceNode(context);
  sourceNode.start(2 * RENDER_QUANTUM_TIME);
  sourceNode.stop(RENDER_QUANTUM_TIME);
  sourceNode.stop(4.5 * RENDER_QUANTUM_TIME);

  sourceNode.playFrames(RENDER_QUANTUM);
  sourceNode.playFrames(RENDER_QUANTUM);
  sourceNode.playFrames(RENDER_QUANTUM); // the quantum holding the start time
  EXPECT_EQ(sourceNode.getPlaybackState(), AudioScheduledSourceNode::PlaybackState::PLAYING);

  sourceNode.playFrames(RENDER_QUANTUM);
  sourceNode.playFrames(RENDER_QUANTUM); // the quantum holding the stop time
  sourceNode.playFrames(RENDER_QUANTUM);
  EXPECT_TRUE(sourceNode.isFinished());
}

TEST_F(AudioScheduledSourceTest, EveryNodeStoppedBeforeStartFiresEnded) {
  // More than the 16 pending events the removed deferred queue held (issue #1530).
  static constexpr size_t NODE_COUNT = 17;
  static constexpr uint64_t FIRST_CALLBACK_ID = 100;

  // None may lose its onended.
  size_t endedCount = 0;
  EXPECT_CALL(
      *eventDispatcher,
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
  // Stopped before start, in one go.
  for (auto &node : nodes) {
    node->stop(RENDER_QUANTUM_TIME);
  }
  for (auto &node : nodes) {
    node->playFrames(RENDER_QUANTUM);
    node->playFrames(RENDER_QUANTUM); // past the stop time
  }
  EXPECT_EQ(endedCount, NODE_COUNT) << "every node stopped before its start must fire onended";

  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, testing::_))
      .Times(testing::AnyNumber());
}

// NOLINTEND

} // namespace audioapi
