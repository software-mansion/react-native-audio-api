#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/graph/ControlGraph.h>
#include <audioapi/core/graph/Graph.h>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/sources/AudioBufferSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/dsp/WsolaStretcher.h>
#include <audioapi/events/AudioEvent.h>
#include <audioapi/utils/Constants.h>
#include <gtest/gtest.h>
#include <test/src/AudioParamTestUtils.h>
#include <test/src/MockEventDispatcher.h>
#include <algorithm>
#include <memory>
#include <numeric>

namespace audioapi {

// NOLINTBEGIN

namespace {

constexpr int SAMPLE_RATE = 24000;
constexpr int QUANTUM = RENDER_QUANTUM_SIZE;
constexpr float MODULATION = 1.0f; // playbackRate.value (1) + modulation → effective rate 2
constexpr size_t NUM_QUANTA = 20;

std::shared_ptr<AudioBuffer> makeSilentBuffer(size_t frames) {
  return std::make_shared<AudioBuffer>(frames, 1, static_cast<float>(SAMPLE_RATE));
}

class TestableAudioBufferSourceNode : public AudioBufferSourceNode {
 public:
  explicit TestableAudioBufferSourceNode(
      const std::shared_ptr<BaseAudioContext> &context,
      const AudioBufferSourceOptions &options)
      : AudioBufferSourceNode(context, options) {}

  using AudioBufferSourceNode::getCurrentPosition;
  using AudioBufferSourceNode::initStretch;
  using AudioBufferSourceNode::isEmpty;
  using AudioBufferSourceNode::setBuffer;
  using AudioBufferSourceNode::vReadIndex_;
};

/// Recovers the concrete audio node owned by a graph node that was just added
/// via Graph::addNode (the unique_ptr payload lives inside the NodeHandle).
template <typename NodeT>
NodeT *nodeOf(graph::ControlGraph::ControlVertex *controlNode) {
  return static_cast<NodeT *>(controlNode->handle->audioNode->asAudioNode());
}

} // namespace

class AudioBufferSourceNodeTest : public ::testing::Test {
 protected:
  std::shared_ptr<test::MockEventDispatcher> eventDispatcher;
  std::shared_ptr<OfflineAudioContext> context;
  graph::ControlGraph::ControlVertex *destinationControlNode = nullptr;

  void SetUp() override {
    eventDispatcher = std::make_shared<test::MockEventDispatcher>();
    context =
        std::make_shared<OfflineAudioContext>(1, 5 * SAMPLE_RATE, SAMPLE_RATE, eventDispatcher);
    auto destination = std::make_unique<AudioDestinationNode>(context->getSampleRate());
    destinationControlNode = context->getGraph()->addNode(std::move(destination));
  }

  /// Registers `node` in the context graph and connects it to the destination
  /// so `processGraph()` will pull through it. Returns the live node pointer
  /// (ownership lives in the graph).
  TestableAudioBufferSourceNode *addNode(std::unique_ptr<TestableAudioBufferSourceNode> node) {
    auto *controlNode = context->getGraph()->addNode(std::move(node));
    EXPECT_TRUE(context->getGraph()->addEdge(controlNode, destinationControlNode).is_ok());
    return nodeOf<TestableAudioBufferSourceNode>(controlNode);
  }

  /// Renders one quantum through the real graph pull path.
  void processGraph() {
    auto out = std::make_shared<DSPAudioBuffer>(QUANTUM, 1, static_cast<float>(SAMPLE_RATE));
    context->processGraph(out.get(), QUANTUM);
  }

  void fillPlaybackRateModulation(TestableAudioBufferSourceNode &node, float modulation) {
    test::modulate(*node.getPlaybackRateParam(), {modulation});
  }

  /// Renders one quantum after refilling BridgeNode-style modulation on playbackRate.
  void renderQuantumWithModulation(TestableAudioBufferSourceNode &node, float modulation) {
    fillPlaybackRateModulation(node, modulation);
    processGraph();
  }

  std::unique_ptr<TestableAudioBufferSourceNode> makeNode(bool pitchCorrection) {
    auto node = makeNodeWithOptions(pitchCorrection);

    // Enough source for NUM_QUANTA at 2x.
    return startWithBuffer(
        std::move(node), makeSilentBuffer(NUM_QUANTA * QUANTUM * 4), pitchCorrection);
  }

  /// Mirrors the HostObject: a pitch-corrected node gets its stretcher initialised
  /// before the buffer lands, and the buffer is handed over as-is (never padded).
  std::unique_ptr<TestableAudioBufferSourceNode> startWithBuffer(
      std::unique_ptr<TestableAudioBufferSourceNode> node,
      const std::shared_ptr<AudioBuffer> &buffer,
      bool pitchCorrection) {
    if (pitchCorrection) {
      auto playbackRateBuffer = std::make_shared<DSPAudioBuffer>(
          static_cast<size_t>(dsp::WsolaStretcher::MAX_PLAYBACK_RATE * QUANTUM),
          1,
          static_cast<float>(SAMPLE_RATE));
      node->initStretch(1, static_cast<float>(SAMPLE_RATE), playbackRateBuffer);
    }

    node->setBuffer(buffer, makeOutputBuffer(), *context->getDisposer());
    node->start(0.0);
    return node;
  }

  std::unique_ptr<TestableAudioBufferSourceNode> makeNodeWithOptions(bool pitchCorrection) {
    BaseAudioBufferSourceOptions baseOptions;
    baseOptions.pitchCorrection = pitchCorrection;
    baseOptions.playbackRate = 1.0f;
    baseOptions.detune = 0.0f;
    return std::make_unique<TestableAudioBufferSourceNode>(
        context, AudioBufferSourceOptions(baseOptions));
  }

  std::unique_ptr<TestableAudioBufferSourceNode> makeNodeWithoutBuffer() {
    return std::make_unique<TestableAudioBufferSourceNode>(
        context, AudioBufferSourceOptions(BaseAudioBufferSourceOptions()));
  }

  /// Sample `i` holds the value `i`, so a rendered sample is the position it was read at.
  std::shared_ptr<AudioBuffer> makeRampBuffer(size_t frames) {
    auto buffer = makeSilentBuffer(frames);
    auto samples = buffer->getChannel(0)->span();
    std::iota(samples.begin(), samples.end(), 0.0f);
    return buffer;
  }

  std::shared_ptr<DSPAudioBuffer> makeOutputBuffer() {
    return std::make_shared<DSPAudioBuffer>(QUANTUM, 1, static_cast<float>(SAMPLE_RATE));
  }
};

/// With pitchCorrection on, processNode() used to call processKRateParam twice per
/// quantum (gate check, then the stretch branch). The first call zeros inputBuffer_,
/// so BridgeNode modulation was dropped and playback ran at .value (1x) instead of the
/// modulated rate. Position must advance at ~2x when modulation = +1 on a 1.0 base rate.
TEST_F(
    AudioBufferSourceNodeTest,
    PitchCorrectionKeepsPlaybackRateModulationAcrossProcessKRateCalls) {
  auto *node = addNode(makeNode(/*pitchCorrection=*/true));

  for (size_t q = 0; q < NUM_QUANTA; ++q) {
    renderQuantumWithModulation(*node, MODULATION);
  }

  constexpr double RENDERED_SECONDS =
      static_cast<double>(NUM_QUANTA * QUANTUM) / static_cast<double>(SAMPLE_RATE);
  constexpr double EXPECTED_POSITION = 2.0 * RENDERED_SECONDS;
  constexpr double TOLERANCE = 2.0 * QUANTUM / static_cast<double>(SAMPLE_RATE);

  EXPECT_NEAR(node->getCurrentPosition(), EXPECTED_POSITION, TOLERANCE)
      << "Expected ~2x source consumption when pitchCorrection is on and playbackRate "
         "is modulated via inputBuffer_ (BridgeNode path). ~1x means the first "
         "processKRateParam call zeroed modulation before the stretch branch read it.";
}

/// Control: without pitchCorrection the gate short-circuits, so processKRateParam runs
/// once and modulation is applied. This must pass even on the buggy mainline path.
TEST_F(AudioBufferSourceNodeTest, WithoutPitchCorrectionPlaybackRateModulationAdvancesAt2x) {
  auto *node = addNode(makeNode(/*pitchCorrection=*/false));

  for (size_t q = 0; q < NUM_QUANTA; ++q) {
    renderQuantumWithModulation(*node, MODULATION);
  }

  constexpr double RENDERED_SECONDS =
      static_cast<double>(NUM_QUANTA * QUANTUM) / static_cast<double>(SAMPLE_RATE);
  constexpr double EXPECTED_POSITION = 2.0 * RENDERED_SECONDS;
  constexpr double TOLERANCE = 2.0 * QUANTUM / static_cast<double>(SAMPLE_RATE);

  EXPECT_NEAR(node->getCurrentPosition(), EXPECTED_POSITION, TOLERANCE);
}

/// Spec ("Playback of AudioBuffer Contents"): a null buffer forces the stop time to
/// currentTime, so a started source with no buffer ends in the first rendered quantum,
/// not when `when` arrives. Without this, processNode() bails on the empty buffer
/// forever and `ended` never fires.
TEST_F(AudioBufferSourceNodeTest, StartedWithNullBufferEndsOnFirstRenderInsteadOfAtStartTime) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 51;
  static constexpr double START_BEYOND_RENDERED_RANGE = 4.0;

  auto *node = addNode(makeNodeWithoutBuffer());
  node->assignOnEndedCallbackId(ENDED_CALLBACK_ID);
  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID))
      .Times(testing::AnyNumber());
  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));

  node->start(START_BEYOND_RENDERED_RANGE, /*offset=*/0.0);
  EXPECT_TRUE(node->isScheduled());

  processGraph();
  EXPECT_TRUE(node->isFinished());

  processGraph(); // `ended` must not fire a second time
}

/// The setter acquires a buffer assigned after start(), so content that lands before
/// the first render is played (WPT audiobuffersource-grain "set buffer after start").
TEST_F(AudioBufferSourceNodeTest, BufferAssignedAfterStartButBeforeFirstRenderIsPlayed) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 52;

  auto *node = addNode(makeNodeWithoutBuffer());
  node->assignOnEndedCallbackId(ENDED_CALLBACK_ID);
  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID))
      .Times(testing::AnyNumber());
  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .Times(0);

  node->start(/*when=*/0.0, /*offset=*/0.0);
  node->setBuffer(
      makeSilentBuffer(NUM_QUANTA * QUANTUM), makeOutputBuffer(), *context->getDisposer());

  processGraph();
  EXPECT_TRUE(node->isPlaying());
  EXPECT_FALSE(node->isEmpty());
}

/// Once a null-buffer source has ended, a buffer assigned later must be dropped instead
/// of resurrecting the node into playing (and ending a second time) at `when`.
TEST_F(AudioBufferSourceNodeTest, BufferAssignedAfterNullBufferSourceEndedIsIgnored) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 53;

  auto *node = addNode(makeNodeWithoutBuffer());
  node->assignOnEndedCallbackId(ENDED_CALLBACK_ID);
  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID))
      .Times(testing::AnyNumber());
  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));

  node->start(/*when=*/0.0, /*offset=*/0.0);
  processGraph();
  EXPECT_TRUE(node->isFinished());

  node->setBuffer(
      makeSilentBuffer(NUM_QUANTA * QUANTUM), makeOutputBuffer(), *context->getDisposer());
  EXPECT_TRUE(node->isEmpty());

  for (size_t q = 0; q < NUM_QUANTA; ++q) {
    processGraph();
  }

  EXPECT_TRUE(node->isFinished());
  EXPECT_TRUE(node->isEmpty());
}

/// Only the control thread publishes the output channel number. Applying an older
/// buffer on the audio thread must not overwrite the width the control thread published
/// for a newer one, or the control thread would skip the renegotiation for the next change.
TEST_F(AudioBufferSourceNodeTest, BufferSwapKeepsControlPublishedOutputChannelNumber) {
  auto *node = addNode(makeNodeWithoutBuffer());
  node->setOutputChannelNumber(1);

  auto olderStereoBuffer =
      std::make_shared<AudioBuffer>(QUANTUM, 2, static_cast<float>(SAMPLE_RATE));
  node->setBuffer(
      olderStereoBuffer,
      std::make_shared<DSPAudioBuffer>(QUANTUM, 2, static_cast<float>(SAMPLE_RATE)),
      *context->getDisposer());

  EXPECT_EQ(node->getOutputChannelNumber(), 1u);
}

/// The stretcher holds ~INPUT_LATENCY + OUTPUT_LATENCY of audio. The buffer used to be
/// copied with that much silence appended so the node outlived its last sample; now
/// the node plays the buffer as handed over and feeds the stretcher silence itself
/// once the source runs dry, ending only after the tail has drained.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectedSourceDrainsStretcherTailAfterBufferEnds) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 54;
  // At the modulated 2x rate the whole buffer is consumed in two quanta.
  static constexpr size_t BUFFER_FRAMES = 2 * QUANTUM * 2;
  static constexpr size_t QUANTA_TO_CONSUME_BUFFER = 2;
  const size_t tailFrames = dsp::WsolaStretcher::latencyTailFrames(SAMPLE_RATE);
  const size_t quantaToDrainTail = tailFrames / (2 * QUANTUM) + 1;

  auto *node = addNode(startWithBuffer(
      makeNodeWithOptions(/*pitchCorrection=*/true),
      makeSilentBuffer(BUFFER_FRAMES),
      /*pitchCorrection=*/true));
  node->assignOnEndedCallbackId(ENDED_CALLBACK_ID);
  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID))
      .Times(testing::AnyNumber());
  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));

  for (size_t q = 0; q < QUANTA_TO_CONSUME_BUFFER; ++q) {
    renderQuantumWithModulation(*node, MODULATION);
  }
  EXPECT_TRUE(node->isPlaying()) << "the source ran dry but the stretcher tail is not drained";

  const double bufferDuration = static_cast<double>(BUFFER_FRAMES) / SAMPLE_RATE;
  size_t quantaUntilEnded = 0;
  while (!node->isFinished() && quantaUntilEnded <= quantaToDrainTail) {
    renderQuantumWithModulation(*node, MODULATION);
    ++quantaUntilEnded;
    if (node->isPlaying()) {
      EXPECT_LE(node->getCurrentPosition(), bufferDuration)
          << "the reported position must not run past the real buffer into the tail";
    }
  }

  EXPECT_TRUE(node->isFinished()) << "the node never ended after the tail drained";
  EXPECT_GE(quantaUntilEnded, quantaToDrainTail - 1);
}

/// Without the stretcher in the loop (rate 1 skips it) there is nothing to drain, so a
/// pitch-corrected node ends as soon as its buffer does.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectedSourceAtUnityRateEndsWithItsBuffer) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 55;
  static constexpr size_t BUFFER_FRAMES = 2 * QUANTUM;

  auto *node = addNode(startWithBuffer(
      makeNodeWithOptions(/*pitchCorrection=*/true),
      makeSilentBuffer(BUFFER_FRAMES),
      /*pitchCorrection=*/true));
  node->assignOnEndedCallbackId(ENDED_CALLBACK_ID);
  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID))
      .Times(testing::AnyNumber());
  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));

  processGraph();
  processGraph();
  EXPECT_TRUE(node->isFinished());
}

/// A source that is disconnected before its stop frame is never pulled again, so its
/// render step (the only place it used to advance to FINISHED) never runs. It must still
/// end once the clock passes the stop frame, fire `ended` exactly once and then be
/// compacted out of the graph, otherwise every stop()+disconnect() churn strands a node.
TEST_F(AudioBufferSourceNodeTest, SourceDisconnectedBeforeStopFrameStillEndsAndIsFreed) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 56;

  auto *graph = context->getGraph().get();
  auto *controlNode = graph->addNode(makeNode(/*pitchCorrection=*/true));
  ASSERT_TRUE(graph->addEdge(controlNode, destinationControlNode).is_ok());
  auto *node = nodeOf<TestableAudioBufferSourceNode>(controlNode);
  std::weak_ptr<graph::NodeHandle> handleWatch = controlNode->handle;

  node->assignOnEndedCallbackId(ENDED_CALLBACK_ID);
  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID))
      .Times(testing::AnyNumber());
  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));

  processGraph();
  ASSERT_TRUE(node->isPlaying());

  // Same JS tick as the stop: the node loses its consumer before the stop frame renders.
  node->stop(context->getCurrentTime());
  ASSERT_TRUE(graph->removeAllEdges(controlNode).is_ok());
  ASSERT_TRUE(graph->removeNode(controlNode).is_ok());

  // Quantum starting at the stop frame itself: still owed to the render path's rules,
  // the stop frame is not strictly in the past yet.
  processGraph();
  EXPECT_FALSE(node->isFinished());

  // First quantum that starts after the stop frame: the unpulled node must finish.
  processGraph();
  EXPECT_TRUE(node->isFinished());

  // Orphaned + finished: compaction releases the graph's handle, the control side frees the
  // ghost. `node` dangles from here on.
  processGraph();
  graph->collectDisposedNodes();
  EXPECT_TRUE(handleWatch.expired()) << "the stranded node was never freed";
}

/// Control: a source that stays connected still finishes through its render step, not the
/// unpulled tick, so a stop frame inside a rendered quantum ends the node within that same
/// quantum exactly as before (the tick could not have done it: the stop frame is not yet in
/// the past at the start of the quantum).
TEST_F(AudioBufferSourceNodeTest, ConnectedSourceStillEndsThroughRenderPath) {
  static constexpr uint64_t ENDED_CALLBACK_ID = 57;

  auto *node = addNode(makeNode(/*pitchCorrection=*/false));
  node->assignOnEndedCallbackId(ENDED_CALLBACK_ID);
  EXPECT_CALL(*eventDispatcher, removeListener(AudioEvent::ENDED, ENDED_CALLBACK_ID))
      .Times(testing::AnyNumber());
  EXPECT_CALL(
      *eventDispatcher,
      dispatchEventFromAudioThread(testing::_, AudioEvent::ENDED, ENDED_CALLBACK_ID, testing::_))
      .WillOnce(testing::Return(true));

  processGraph();
  ASSERT_TRUE(node->isPlaying());

  node->stop(context->getCurrentTime() + 0.5 * QUANTUM / SAMPLE_RATE);
  processGraph();
  EXPECT_TRUE(node->isFinished());
  processGraph(); // `ended` must not fire a second time
}

/// Spec: `duration` in start(when, offset, duration) counts buffer content, not context time.
TEST_F(AudioBufferSourceNodeTest, StartDurationCountsBufferTimeAtPlaybackRate) {
  BaseAudioBufferSourceOptions baseOptions;
  baseOptions.playbackRate = 2.0f;
  auto *node = addNode(
      std::make_unique<TestableAudioBufferSourceNode>(
          context, AudioBufferSourceOptions(baseOptions)));

  auto buffer = makeSilentBuffer(8 * QUANTUM);
  for (auto &sample : buffer->getChannel(0)->span()) {
    sample = 1.0f;
  }
  node->setBuffer(buffer, makeOutputBuffer(), *context->getDisposer());

  // 3.5 quanta of buffer content: 1.75 quanta of output at 2x.
  constexpr size_t DURATION_FRAMES = 3 * QUANTUM + QUANTUM / 2;
  node->start(0.0, 0.0, static_cast<double>(DURATION_FRAMES) / SAMPLE_RATE);

  auto out = std::make_shared<DSPAudioBuffer>(QUANTUM, 1, static_cast<float>(SAMPLE_RATE));
  size_t played = 0;
  for (int q = 0; q < 3; ++q) {
    context->processGraph(out.get(), QUANTUM);
    for (float sample : out->getChannel(0)->span()) {
      played += sample != 0.0f ? 1 : 0;
    }
  }

  EXPECT_EQ(played, DURATION_FRAMES / 2);
  EXPECT_TRUE(node->isFinished());
}

/// Spec: with loop on, `duration` still counts buffer content, across loop iterations.
TEST_F(AudioBufferSourceNodeTest, StartDurationCountsBufferTimeAcrossLoops) {
  BaseAudioBufferSourceOptions baseOptions;
  baseOptions.playbackRate = 2.0f;
  auto *node = addNode(
      std::make_unique<TestableAudioBufferSourceNode>(
          context, AudioBufferSourceOptions(baseOptions)));
  node->setLoop(true);

  auto buffer = makeSilentBuffer(QUANTUM);
  for (auto &sample : buffer->getChannel(0)->span()) {
    sample = 1.0f;
  }
  node->setBuffer(buffer, makeOutputBuffer(), *context->getDisposer());

  // Three and a half passes over the one-quantum buffer: 1.75 quanta of output at 2x.
  constexpr size_t DURATION_FRAMES = 3 * QUANTUM + QUANTUM / 2;
  node->start(0.0, 0.0, static_cast<double>(DURATION_FRAMES) / SAMPLE_RATE);

  auto out = std::make_shared<DSPAudioBuffer>(QUANTUM, 1, static_cast<float>(SAMPLE_RATE));
  size_t played = 0;
  for (int q = 0; q < 3; ++q) {
    context->processGraph(out.get(), QUANTUM);
    for (float sample : out->getChannel(0)->span()) {
      played += sample != 0.0f ? 1 : 0;
    }
  }

  EXPECT_EQ(played, DURATION_FRAMES / 2);
  EXPECT_TRUE(node->isFinished());
}

/// Spec: with pitch correction on, `duration` still counts buffer content.
TEST_F(AudioBufferSourceNodeTest, StartDurationCountsBufferTimeWithPitchCorrection) {
  BaseAudioBufferSourceOptions baseOptions;
  baseOptions.pitchCorrection = true;
  baseOptions.playbackRate = 2.0f;
  auto *node = addNode(
      std::make_unique<TestableAudioBufferSourceNode>(
          context, AudioBufferSourceOptions(baseOptions)));
  auto playbackRateBuffer = std::make_shared<DSPAudioBuffer>(
      static_cast<size_t>(dsp::WsolaStretcher::MAX_PLAYBACK_RATE * QUANTUM),
      1,
      static_cast<float>(SAMPLE_RATE));
  node->initStretch(1, static_cast<float>(SAMPLE_RATE), playbackRateBuffer);
  node->setBuffer(makeSilentBuffer(8 * QUANTUM), makeOutputBuffer(), *context->getDisposer());

  constexpr size_t DURATION_FRAMES = 3 * QUANTUM + QUANTUM / 2;
  node->start(0.0, 0.0, static_cast<double>(DURATION_FRAMES) / SAMPLE_RATE);

  for (int q = 0; q < 3; ++q) {
    processGraph();
  }

  EXPECT_DOUBLE_EQ(node->getCurrentPosition(), static_cast<double>(DURATION_FRAMES) / SAMPLE_RATE);
}

/// Spec: start() keeps `duration` for a buffer assigned later, and counts that buffer's content.
TEST_F(AudioBufferSourceNodeTest, StartDurationCountsContentOfBufferAssignedAfterStart) {
  static constexpr int BUFFER_SAMPLE_RATE = SAMPLE_RATE / 2;
  auto *node = addNode(makeNodeWithoutBuffer());

  constexpr size_t DURATION_FRAMES = QUANTUM + QUANTUM / 2;
  node->start(0.0, 0.0, static_cast<double>(DURATION_FRAMES) / BUFFER_SAMPLE_RATE);

  auto buffer =
      std::make_shared<AudioBuffer>(8 * QUANTUM, 1, static_cast<float>(BUFFER_SAMPLE_RATE));
  for (auto &sample : buffer->getChannel(0)->span()) {
    sample = 1.0f;
  }
  node->setBuffer(buffer, makeOutputBuffer(), *context->getDisposer());

  auto out = std::make_shared<DSPAudioBuffer>(QUANTUM, 1, static_cast<float>(SAMPLE_RATE));
  size_t played = 0;
  for (int q = 0; q < 4; ++q) {
    context->processGraph(out.get(), QUANTUM);
    for (float sample : out->getChannel(0)->span()) {
      played += sample != 0.0f ? 1 : 0;
    }
  }

  // The buffer runs at half the context rate, so each buffer frame lasts two output frames.
  EXPECT_EQ(played, 2 * DURATION_FRAMES);
  EXPECT_TRUE(node->isFinished());
}

/// Spec: `duration` is compared against unrounded buffer time, so a fractional frame counts.
TEST_F(AudioBufferSourceNodeTest, StartDurationKeepsFractionalBufferFrames) {
  BaseAudioBufferSourceOptions baseOptions;
  baseOptions.playbackRate = 0.25f;
  auto *node = addNode(
      std::make_unique<TestableAudioBufferSourceNode>(
          context, AudioBufferSourceOptions(baseOptions)));

  auto buffer = makeSilentBuffer(8 * QUANTUM);
  for (auto &sample : buffer->getChannel(0)->span()) {
    sample = 1.0f;
  }
  node->setBuffer(buffer, makeOutputBuffer(), *context->getDisposer());

  constexpr double DURATION_FRAMES = 1.5;
  node->start(0.0, 0.0, DURATION_FRAMES / SAMPLE_RATE);

  auto out = std::make_shared<DSPAudioBuffer>(QUANTUM, 1, static_cast<float>(SAMPLE_RATE));
  context->processGraph(out.get(), QUANTUM);
  size_t played = 0;
  for (float sample : out->getChannel(0)->span()) {
    played += sample != 0.0f ? 1 : 0;
  }

  EXPECT_EQ(played, 6U);
}

/// A buffer at half the context rate feeds WSOLA one buffer frame per two output frames.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectionReadsBufferAtItsOwnSampleRate) {
  static constexpr int BUFFER_SAMPLE_RATE = SAMPLE_RATE / 2;
  BaseAudioBufferSourceOptions baseOptions;
  baseOptions.pitchCorrection = true;
  baseOptions.playbackRate = 2.0f;
  auto *node = addNode(
      std::make_unique<TestableAudioBufferSourceNode>(
          context, AudioBufferSourceOptions(baseOptions)));
  auto playbackRateBuffer = std::make_shared<DSPAudioBuffer>(
      static_cast<size_t>(dsp::WsolaStretcher::MAX_PLAYBACK_RATE * QUANTUM),
      1,
      static_cast<float>(SAMPLE_RATE));
  node->initStretch(1, static_cast<float>(SAMPLE_RATE), playbackRateBuffer);
  node->setBuffer(
      std::make_shared<AudioBuffer>(8 * QUANTUM, 1, static_cast<float>(BUFFER_SAMPLE_RATE)),
      makeOutputBuffer(),
      *context->getDisposer());
  node->start(0.0);

  constexpr int QUANTA = 3;
  for (int q = 0; q < QUANTA; ++q) {
    processGraph();
  }

  // Each quantum stretches 2 * QUANTUM output-rate frames, which is QUANTUM buffer frames.
  EXPECT_DOUBLE_EQ(
      node->getCurrentPosition(), static_cast<double>(QUANTA * QUANTUM) / BUFFER_SAMPLE_RATE);
}

/// Spec: loop points are buffer time, so they become frames at the buffer's sample rate.
TEST_F(AudioBufferSourceNodeTest, LoopPointsUseBufferSampleRate) {
  static constexpr int BUFFER_SAMPLE_RATE = SAMPLE_RATE / 2;
  auto *node = addNode(makeNodeWithoutBuffer());
  node->setLoop(true);
  constexpr size_t LOOP_END_FRAMES = 3 * QUANTUM / 8;
  node->setLoopEnd(static_cast<double>(LOOP_END_FRAMES) / BUFFER_SAMPLE_RATE);
  node->setBuffer(
      std::make_shared<AudioBuffer>(8 * QUANTUM, 1, static_cast<float>(BUFFER_SAMPLE_RATE)),
      makeOutputBuffer(),
      *context->getDisposer());
  node->start(0.0);

  processGraph();

  // One quantum reads QUANTUM / 2 buffer frames, wrapping once past the loop end.
  constexpr size_t EXPECTED_FRAMES = QUANTUM / 2 - LOOP_END_FRAMES;
  EXPECT_DOUBLE_EQ(
      node->getCurrentPosition(), static_cast<double>(EXPECTED_FRAMES) / BUFFER_SAMPLE_RATE);
}

/// `frame / sampleRate * sampleRate` lands just below both of these frames, which must not cut the
/// loop short or start it early.
TEST_F(AudioBufferSourceNodeTest, LoopPointsOnWholeFramesAreNotTruncated) {
  constexpr int LOOP_START_FRAME = 27;
  constexpr int LOOP_END_FRAME = 49;
  auto *node = addNode(makeNodeWithoutBuffer());
  node->setLoop(true);
  node->setLoopStart(static_cast<double>(LOOP_START_FRAME) / SAMPLE_RATE);
  node->setLoopEnd(static_cast<double>(LOOP_END_FRAME) / SAMPLE_RATE);
  node->setBuffer(makeRampBuffer(QUANTUM), makeOutputBuffer(), *context->getDisposer());
  node->start(0.0, static_cast<double>(LOOP_START_FRAME) / SAMPLE_RATE);

  auto out = std::make_shared<DSPAudioBuffer>(QUANTUM, 1, static_cast<float>(SAMPLE_RATE));
  context->processGraph(out.get(), QUANTUM);

  int expected = LOOP_START_FRAME;
  for (float sample : out->getChannel(0)->span()) {
    ASSERT_EQ(sample, static_cast<float>(expected));
    expected = expected + 1 == LOOP_END_FRAME ? LOOP_START_FRAME : expected + 1;
  }
}

/// A loop range outside the buffer (loopStart past its end) must not hang the render thread.
TEST_F(AudioBufferSourceNodeTest, LoopWithLoopStartPastBufferEndRendersWithoutHanging) {
  auto *node = addNode(makeNodeWithoutBuffer());
  node->setLoop(true);
  node->setLoopStart(10.0);
  node->setLoopEnd(11.0);
  node->setBuffer(
      std::make_shared<AudioBuffer>(8 * QUANTUM, 1, static_cast<float>(SAMPLE_RATE)),
      makeOutputBuffer(),
      *context->getDisposer());
  node->start(0.0);

  processGraph();
  SUCCEED();
}

/// Spec: start() keeps `offset` for a buffer assigned later, and counts it in that buffer's time.
TEST_F(AudioBufferSourceNodeTest, StartOffsetAppliesToBufferAssignedAfterStart) {
  static constexpr int BUFFER_SAMPLE_RATE = SAMPLE_RATE / 2;
  auto *node = addNode(makeNodeWithoutBuffer());

  constexpr size_t OFFSET_FRAMES = 2 * QUANTUM;
  node->start(0.0, static_cast<double>(OFFSET_FRAMES) / BUFFER_SAMPLE_RATE);
  node->setBuffer(
      std::make_shared<AudioBuffer>(8 * QUANTUM, 1, static_cast<float>(BUFFER_SAMPLE_RATE)),
      makeOutputBuffer(),
      *context->getDisposer());

  EXPECT_DOUBLE_EQ(
      node->getCurrentPosition(), static_cast<double>(OFFSET_FRAMES) / BUFFER_SAMPLE_RATE);
}

/// Spec: without a valid loop range the whole buffer loops, so `loopEnd` must not limit the offset.
TEST_F(AudioBufferSourceNodeTest, LoopingSourceKeepsStartOffsetWithoutValidLoopRange) {
  constexpr int OFFSET_FRAMES = 100;
  struct LoopRange {
    double start;
    double end;
  };
  for (const auto [loopStart, loopEnd] : {LoopRange{0.0, 0.0}, LoopRange{300.0, 50.0}}) {
    auto *node = addNode(makeNodeWithoutBuffer());
    node->setLoop(true);
    node->setLoopStart(loopStart / SAMPLE_RATE);
    node->setLoopEnd(loopEnd / SAMPLE_RATE);
    node->setBuffer(makeRampBuffer(8 * QUANTUM), makeOutputBuffer(), *context->getDisposer());
    node->start(0.0, static_cast<double>(OFFSET_FRAMES) / SAMPLE_RATE);

    EXPECT_EQ(node->vReadIndex_, OFFSET_FRAMES);
  }
}

/// Spec: a `duration` of zero plays no buffer content.
TEST_F(AudioBufferSourceNodeTest, StartWithZeroDurationPlaysNothing) {
  auto *node = addNode(makeNodeWithoutBuffer());
  auto buffer = makeSilentBuffer(8 * QUANTUM);
  for (auto &sample : buffer->getChannel(0)->span()) {
    sample = 1.0f;
  }
  node->setBuffer(buffer, makeOutputBuffer(), *context->getDisposer());
  node->start(0.0, 0.0, 0.0);

  auto out = std::make_shared<DSPAudioBuffer>(QUANTUM, 1, static_cast<float>(SAMPLE_RATE));
  context->processGraph(out.get(), QUANTUM);
  for (float sample : out->getChannel(0)->span()) {
    EXPECT_EQ(sample, 0.0f);
  }
  EXPECT_TRUE(node->isFinished());
}

/// `loop` passed to the constructor must loop like the setter does.
TEST_F(AudioBufferSourceNodeTest, LoopFromConstructorOptionsKeepsPlayingPastBufferEnd) {
  AudioBufferSourceOptions options{BaseAudioBufferSourceOptions()};
  options.loop = true;
  auto *node = addNode(std::make_unique<TestableAudioBufferSourceNode>(context, options));
  node->setBuffer(makeSilentBuffer(2 * QUANTUM), makeOutputBuffer(), *context->getDisposer());
  node->start(0.0);

  for (size_t q = 0; q < NUM_QUANTA; ++q) {
    processGraph();
  }

  EXPECT_TRUE(node->isPlaying());
}

/// Returning to rate 1 must read on from between two frames, not skip back to a whole one.
TEST_F(AudioBufferSourceNodeTest, ReturningToUnityRateKeepsFractionalPosition) {
  constexpr float RATE = 1.3f;
  constexpr float TOLERANCE = 1e-3f;
  auto *node = addNode(startWithBuffer(
      makeNodeWithOptions(/*pitchCorrection=*/false), makeRampBuffer(8 * QUANTUM), false));

  node->getPlaybackRateParam()->setValue(RATE);
  processGraph();
  node->getPlaybackRateParam()->setValue(1.0f);

  auto out = std::make_shared<DSPAudioBuffer>(QUANTUM, 1, static_cast<float>(SAMPLE_RATE));
  float expected = RATE * QUANTUM;
  for (int q = 0; q < 2; ++q) {
    context->processGraph(out.get(), QUANTUM);
    for (float sample : out->getChannel(0)->span()) {
      ASSERT_NEAR(sample, expected, TOLERANCE);
      expected += 1.0f;
    }
  }
}

/// `frame / sampleRate * sampleRate` can land just below `frame`. That noise must not count as a
/// fractional position, or the source would interpolate instead of copying blocks.
TEST_F(AudioBufferSourceNodeTest, StartOffsetOnWholeFrameHasNoFractionalPosition) {
  auto *node = addNode(makeNodeWithoutBuffer());
  node->setBuffer(makeRampBuffer(8 * QUANTUM), makeOutputBuffer(), *context->getDisposer());

  for (int frame = 0; frame < 8 * QUANTUM; ++frame) {
    node->start(0.0, static_cast<double>(frame) / SAMPLE_RATE);
    ASSERT_EQ(node->vReadIndex_, static_cast<double>(frame));
  }
}

/// A node waiting for its start time skips rendering, so its buffer still holds the audio from
/// before the pause.
TEST_F(AudioBufferSourceNodeTest, WaitingToResumeStaysSilentUntilTheResumeFrame) {
  constexpr int RESUME = 3 * QUANTUM + 50;
  auto buffer = makeSilentBuffer(8 * QUANTUM);
  std::ranges::fill(buffer->getChannel(0)->span(), 1.0f);
  auto *node = addNode(startWithBuffer(makeNodeWithOptions(false), buffer, false));
  processGraph();
  node->pause();
  node->resume(static_cast<double>(RESUME) / SAMPLE_RATE, context->getCurrentTime());

  auto out = makeOutputBuffer();
  for (int frame = QUANTUM; frame < 5 * QUANTUM; ++frame) {
    if (frame % QUANTUM == 0) {
      context->processGraph(out.get(), QUANTUM);
    }
    ASSERT_EQ(out->getChannel(0)->span()[frame % QUANTUM], frame < RESUME ? 0.0f : 1.0f)
        << "frame " << frame;
  }
}

/// Params belong to the context's timeline, so they move before the node starts, and modulation
/// from that time must not pile up for later.
TEST_F(AudioBufferSourceNodeTest, ParamsRunWhileWaitingForStart) {
  constexpr float RATE = 0.5f;
  auto *node = addNode(makeNodeWithoutBuffer());
  node->setBuffer(makeRampBuffer(8 * QUANTUM), makeOutputBuffer(), *context->getDisposer());
  node->start(3.0 * QUANTUM / SAMPLE_RATE);
  node->getPlaybackRateParam()->setValueAtTime(RATE, 1.0 * QUANTUM / SAMPLE_RATE);

  processGraph();
  EXPECT_EQ(node->getPlaybackRateParam()->getValue(), 1.0f);
  renderQuantumWithModulation(*node, MODULATION);
  EXPECT_EQ(node->getPlaybackRateParam()->getValue(), RATE);
  processGraph();
  ASSERT_TRUE(node->isScheduled());

  processGraph();
  EXPECT_EQ(node->vReadIndex_, static_cast<double>(RATE) * QUANTUM);
}

TEST_F(AudioBufferSourceNodeTest, StopTimeBeforeStartTimeEndsAWaitingNode) {
  auto *node = addNode(makeNodeWithoutBuffer());
  node->setBuffer(makeSilentBuffer(QUANTUM), makeOutputBuffer(), *context->getDisposer());
  node->start(5.0 * QUANTUM / SAMPLE_RATE);
  node->stop(1.5 * QUANTUM / SAMPLE_RATE);

  processGraph();
  EXPECT_TRUE(node->isScheduled());
  processGraph();
  EXPECT_TRUE(node->isFinished());
}

// NOLINTEND

} // namespace audioapi
