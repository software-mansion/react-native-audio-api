#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/graph/ControlGraph.h>
#include <audioapi/core/graph/Graph.h>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/sources/AudioBufferSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/dsp/Wsola.h>
#include <audioapi/events/AudioEvent.h>
#include <audioapi/utils/AudioThreadAllocationGuard.h>
#include <audioapi/utils/Constants.h>
#include <gtest/gtest.h>
#include <test/src/AudioParamTestUtils.h>
#include <test/src/MockEventDispatcher.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <numeric>
#include <vector>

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
  using AudioBufferSourceNode::isEmpty;
  using AudioBufferSourceNode::setBuffer;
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
      node->enablePitchCorrection(1);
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

  static constexpr float LEVEL = 0.5f;

  /// A started pitch-corrected node playing `frames` frames of the constant LEVEL.
  TestableAudioBufferSourceNode *addLevelNode(size_t frames) {
    auto level = makeSilentBuffer(frames);
    std::ranges::fill(level->getChannel(0)->span(), LEVEL);
    return addNode(startWithBuffer(
        makeNodeWithOptions(/*pitchCorrection=*/true), level, /*pitchCorrection=*/true));
  }

  /// Renders `node` at `rateAt(quantum)` until it finishes and returns the output.
  std::vector<float> renderToEnd(
      TestableAudioBufferSourceNode &node,
      size_t maxQuanta,
      const std::function<float(size_t)> &rateAt) {
    std::vector<float> rendered;
    auto out = makeOutputBuffer();
    for (size_t q = 0; q < maxQuanta && !node.isFinished(); ++q) {
      fillPlaybackRateModulation(node, rateAt(q) - 1.0f);
      context->processGraph(out.get(), QUANTUM);
      const auto samples = out->getChannel(0)->span();
      rendered.insert(rendered.end(), samples.begin(), samples.end());
    }
    return rendered;
  }

  static double countHeard(const std::vector<float> &rendered) {
    return static_cast<double>(
        std::ranges::count_if(rendered, [](float sample) { return sample > LEVEL / 2; }));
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

/// The stretcher reads tens of milliseconds ahead. None of that may be heard as a late start or a
/// late end, not even for a buffer shorter than what it reads.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectedSourceStartsAndEndsOnTime) {
  static constexpr float RATE = 2.0f;
  static constexpr size_t START_FRAME = 2 * QUANTUM + 50;

  for (const size_t bufferFrames : {4 * QUANTUM, 100 * QUANTUM}) {
    auto *node = addLevelNode(bufferFrames);
    const double contextFrame = context->getCurrentTime() * SAMPLE_RATE;
    node->start((contextFrame + START_FRAME) / SAMPLE_RATE, /*offset=*/0.0);

    const auto rendered = renderToEnd(*node, 200, [](size_t) { return RATE; });

    EXPECT_TRUE(node->isFinished());
    const auto firstHeard =
        std::ranges::find_if(rendered, [](float sample) { return sample != 0.0f; });
    EXPECT_EQ(std::distance(rendered.begin(), firstHeard), START_FRAME);
    EXPECT_NEAR(countHeard(rendered), bufferFrames / RATE, QUANTUM);
    EXPECT_NEAR(rendered.size(), START_FRAME + bufferFrames / RATE, 2 * QUANTUM);
  }
}

/// 1.4 * 128 is not a whole number of frames. Rounding it up every quantum used to feed the
/// stretcher faster than it plays, so its delay grew and the end of the source was cut off.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectedPlaybackDoesNotDriftAtFractionalRates) {
  static constexpr float RATE = 1.4f;
  static constexpr size_t BUFFER_FRAMES = 60 * SAMPLE_RATE;

  auto *node = addLevelNode(BUFFER_FRAMES);
  const auto rendered = renderToEnd(*node, BUFFER_FRAMES / QUANTUM, [](size_t) { return RATE; });

  EXPECT_TRUE(node->isFinished());
  EXPECT_NEAR(countHeard(rendered), BUFFER_FRAMES / RATE, QUANTUM);
}

/// The reported position is what is heard, not how far the stretcher has read, across rate
/// changes and across a loop.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectedPositionFollowsWhatIsHeard) {
  static constexpr size_t BUFFER_FRAMES = 40 * QUANTUM;
  static constexpr double LOOP_START = 10.0 * QUANTUM;
  static constexpr double LOOP_LENGTH = BUFFER_FRAMES - LOOP_START;

  auto *node = addLevelNode(BUFFER_FRAMES);
  node->setLoopStart(LOOP_START / SAMPLE_RATE);
  node->setLoopEnd(static_cast<double>(BUFFER_FRAMES) / SAMPLE_RATE);
  node->setLoop(true);

  double expectedFrame = 0.0;
  for (size_t q = 0; q < 200; ++q) {
    const float rate = (q / 25) % 2 == 0 ? 1.0f : 1.5f;
    renderQuantumWithModulation(*node, rate - 1.0f);
    expectedFrame += rate * QUANTUM;
    if (expectedFrame >= BUFFER_FRAMES) {
      expectedFrame -= LOOP_LENGTH;
    }
    // At the wrap itself either end of the loop is right.
    const double difference = std::abs(node->getCurrentPosition() * SAMPLE_RATE - expectedFrame);
    EXPECT_LE(std::min(difference, std::abs(LOOP_LENGTH - difference)), 2.0) << "quantum " << q;
  }
}

/// Pieces of a recording played by one node each have to join up, so every node starts on its first
/// frame and ends on its last one, exactly when a source without pitch correction does.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectedSourceStartsAndEndsOnItsOwnSamples) {
  for (const float rate : {0.6f, 1.0f, 1.3f, 2.0f, 4.0f}) {
    for (const size_t frames : {size_t{100}, size_t{1000}, size_t{4800}, size_t{20000}}) {
      auto buffer = makeSilentBuffer(frames);
      const auto samples = buffer->getChannel(0)->span();
      for (size_t i = 0; i < frames; ++i) {
        // A rising tone never repeats, so a sample from the wrong place does not match.
        const double time = static_cast<double>(i) / SAMPLE_RATE;
        samples[i] = 0.5f + 0.4f * static_cast<float>(std::sin(time * (900.0 + 2000.0 * time)));
      }
      auto *node = addNode(startWithBuffer(
          makeNodeWithOptions(/*pitchCorrection=*/true), buffer, /*pitchCorrection=*/true));

      const auto rendered = renderToEnd(*node, 500, [&](size_t) { return rate; });

      const auto heard = static_cast<size_t>(std::ceil(static_cast<float>(frames) / rate - 1e-3f));
      ASSERT_GE(rendered.size(), heard);
      EXPECT_NEAR(rendered[0], samples[0], 1e-4f) << frames << " frames at " << rate;
      EXPECT_NEAR(rendered[heard - 1], samples[frames - 1], 1e-3f)
          << frames << " frames at " << rate;
      if (heard < rendered.size()) {
        EXPECT_EQ(rendered[heard], 0.0f) << frames << " frames at " << rate;
      }
      if (rate == 1.0f) {
        EXPECT_TRUE(std::equal(samples.begin(), samples.end(), rendered.begin())) << frames;
      }
    }
  }
}

/// At rate 1 pitch correction must not be noticeable: same samples, same time.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectionAtUnityRateEqualsPlaybackWithoutIt) {
  static constexpr size_t START_FRAME = QUANTUM + 50;
  static constexpr double OFFSET = 0.0125;
  static constexpr double DURATION = 0.2;

  for (const int bufferSampleRate : {SAMPLE_RATE, SAMPLE_RATE / 2, 2 * SAMPLE_RATE, 44100}) {
    for (const bool loop : {false, true}) {
      SCOPED_TRACE(::testing::Message() << bufferSampleRate << " Hz" << (loop ? ", looped" : ""));
      const auto render = [&](bool pitchCorrection) {
        const auto frames = static_cast<size_t>(bufferSampleRate / 8);
        auto buffer =
            std::make_shared<AudioBuffer>(frames, 1, static_cast<float>(bufferSampleRate));
        for (size_t i = 0; i < frames; ++i) {
          const double time = static_cast<double>(i) / bufferSampleRate;
          buffer->getChannel(0)->span()[i] =
              static_cast<float>(std::sin(time * (900.0 + 2000.0 * time)));
        }
        auto *node =
            addNode(startWithBuffer(makeNodeWithOptions(pitchCorrection), buffer, pitchCorrection));
        node->setLoop(loop);
        const auto now = static_cast<double>(context->getCurrentSampleFrame());
        node->start((now + START_FRAME) / SAMPLE_RATE, OFFSET, DURATION);
        return renderToEnd(*node, 200, [](size_t) { return 1.0f; });
      };

      const auto plain = render(false);
      const auto corrected = render(true);

      ASSERT_EQ(corrected.size(), plain.size());
      ASSERT_NE(plain[START_FRAME], 0.0f);
      for (size_t i = 0; i < plain.size(); ++i) {
        ASSERT_NEAR(corrected[i], plain[i], 1e-5f) << "frame " << i;
      }
    }
  }
}

/// Every piece has a node of its own, started on the frame after the one before it should end. Any
/// latency would leave a gap at the cut, and any mismatch a crackle. The speed also changes while they
/// play, at any distance from the cuts.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectedBuffersPlayedBackToBackJoinUp) {
  static constexpr float FREQUENCY = 200.0f;
  static constexpr size_t FIRST_START = QUANTUM + 50;
  static constexpr size_t PIECES = 6;
  /// Shorter than a piece, and it drifts against the cuts.
  static constexpr size_t QUANTA_PER_RATE = 7;
  const float maxStep = 2.0f * PI * FREQUENCY / SAMPLE_RATE;

  const std::vector<std::vector<float>> plans{
      {0.5f},
      {0.75f},
      {1.0f},
      {1.3f},
      {2.0f},
      {3.0f},
      {1.0f, 1.5f},
      {0.6f, 1.0f, 2.0f},
      {1.2f, 0.5f, 3.0f, 0.8f, 1.0f},
      {0.52f, 3.7f}};
  for (size_t planIndex = 0; planIndex < plans.size(); ++planIndex) {
    const auto &rates = plans[planIndex];
    const auto rateInQuantum = [&](size_t quantum) {
      return rates[quantum / QUANTA_PER_RATE % rates.size()];
    };
    // 100 ms or more, and never a whole number of quanta or periods.
    for (const size_t pieceFrames : {size_t{2411}, size_t{5003}}) {
      SCOPED_TRACE(::testing::Message() << pieceFrames << " frames, plan " << planIndex);
      std::vector<float> audio(PIECES * pieceFrames);
      for (size_t i = 0; i < audio.size(); ++i) {
        audio[i] = static_cast<float>(
            std::cos(2.0 * M_PI * FREQUENCY * static_cast<double>(i) / SAMPLE_RATE));
      }
      // Where each piece starts, and last where the audio ends.
      std::vector<size_t> starts{FIRST_START};
      while (starts.size() <= PIECES) {
        size_t frame = starts.back();
        for (auto left = static_cast<double>(pieceFrames); left > 1e-3;) {
          const double rate = rateInQuantum(frame / QUANTUM);
          const size_t untilNextQuantum = QUANTUM - frame % QUANTUM;
          const size_t played =
              std::min(untilNextQuantum, static_cast<size_t>(std::ceil(left / rate - 1e-6)));
          left -= static_cast<double>(played) * rate;
          frame += played;
        }
        starts.push_back(frame);
      }
      const size_t end = starts.back();

      const size_t now = context->getCurrentSampleFrame();
      for (size_t piece = 0; piece < PIECES; ++piece) {
        auto buffer = makeSilentBuffer(pieceFrames);
        std::copy_n(
            audio.begin() + static_cast<std::ptrdiff_t>(piece * pieceFrames),
            pieceFrames,
            buffer->getChannel(0)->begin());
        BaseAudioBufferSourceOptions options;
        options.pitchCorrection = true;
        options.playbackRate = rates[0];
        auto *node = addNode(startWithBuffer(
            std::make_unique<TestableAudioBufferSourceNode>(
                context, AudioBufferSourceOptions(options)),
            buffer,
            /*pitchCorrection=*/true));
        if (rates.size() > 1) {
          for (size_t quantum = 0; quantum * QUANTUM < end; quantum += QUANTA_PER_RATE) {
            node->getPlaybackRateParam()->setValueAtTime(
                rateInQuantum(quantum), static_cast<double>(now + quantum * QUANTUM) / SAMPLE_RATE);
          }
        }
        node->start(static_cast<double>(now + starts[piece]) / SAMPLE_RATE, 0.0);
      }

      std::vector<float> rendered;
      auto out = makeOutputBuffer();
      while (rendered.size() < end + QUANTUM) {
        context->processGraph(out.get(), QUANTUM);
        const auto samples = out->getChannel(0)->span();
        rendered.insert(rendered.end(), samples.begin(), samples.end());
      }

      EXPECT_EQ(rendered[FIRST_START - 1], 0.0f);
      EXPECT_EQ(rendered[end], 0.0f);
      for (size_t piece = 0; piece < PIECES; ++piece) {
        EXPECT_NEAR(rendered[starts[piece]], audio[piece * pieceFrames], 1e-4f)
            << "start of " << piece;
        EXPECT_NEAR(rendered[starts[piece + 1] - 1], audio[(piece + 1) * pieceFrames - 1], 1e-3f)
            << "end of " << piece;
      }
      for (size_t piece = 0; piece < PIECES; ++piece) {
        constexpr size_t framesPerRate = QUANTUM * QUANTA_PER_RATE;
        constexpr size_t TOO_LATE = SAMPLE_RATE / 100;
        const size_t cut = starts[piece + 1];
        // Right before a cut there is no time left to even out a new speed: what has to be skipped
        // is crossed quickly, but still smoothly.
        const bool changesLate = rates.size() > 1 && cut % framesPerRate < TOO_LATE;
        const size_t lateFrom = changesLate ? cut - cut % framesPerRate : cut;
        for (size_t i = std::max(starts[piece], FIRST_START + 1); i < cut; ++i) {
          ASSERT_LE(std::abs(rendered[i] - rendered[i - 1]), maxStep * (i < lateFrom ? 1.1f : 2.0f))
              << "frame " << i << ", " << cut - i << " before the cut";
        }
      }
      if (rates == std::vector{1.0f}) {
        EXPECT_TRUE(std::equal(audio.begin(), audio.end(), rendered.begin() + FIRST_START));
      }
    }
  }
}

/// Slowing down repeats audio, and at the start of a short buffer there is little to repeat. Splicing
/// to before its first frame used to jump from silence into the audio.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectedShortBuffersHaveNoJumps) {
  static constexpr float FREQUENCY = 200.0f;
  const float maxStep = 2.0f * PI * FREQUENCY / SAMPLE_RATE;

  for (const float rate : {0.3f, 0.5f, 0.75f, 1.25f, 2.0f}) {
    for (const size_t frames : {size_t{241}, size_t{481}, size_t{961}, size_t{2401}}) {
      auto buffer = makeSilentBuffer(frames);
      for (size_t i = 0; i < frames; ++i) {
        // Starts and ends away from 0, where a jump to silence shows.
        buffer->getChannel(0)->span()[i] = static_cast<float>(
            std::cos(2.0 * M_PI * FREQUENCY * static_cast<double>(i) / SAMPLE_RATE));
      }
      auto *node = addNode(startWithBuffer(
          makeNodeWithOptions(/*pitchCorrection=*/true), buffer, /*pitchCorrection=*/true));

      const auto rendered = renderToEnd(*node, 500, [&](size_t) { return rate; });

      const auto heard = static_cast<size_t>(static_cast<float>(frames) / rate);
      float largestStep = 0.0f;
      for (size_t i = 1; i < heard; ++i) {
        largestStep = std::max(largestStep, std::abs(rendered[i] - rendered[i - 1]));
      }
      EXPECT_LE(largestStep, maxStep * 1.5f) << frames << " frames at " << rate;
    }
  }
}

TEST_F(AudioBufferSourceNodeTest, PitchCorrectedLoopAndDetuneChangesDoNotAllocate) {
  static constexpr double SECOND = 1.0;
  auto *node = addNode(startWithBuffer(
      makeNodeWithOptions(/*pitchCorrection=*/true),
      makeSilentBuffer(2 * SAMPLE_RATE),
      /*pitchCorrection=*/true));
  auto out = makeOutputBuffer();

  AudioThreadAllocationGuard::Scope guard;
  node->setLoopEnd(SECOND / 4);
  node->setLoop(true);
  for (size_t q = 0; q < 4000; ++q) {
    if (q % 7 == 0) {
      node->setLoopEnd(SECOND / 4 * static_cast<double>(1 + q % 3));
    }
    if (q % 50 == 0) {
      node->setLoop(q % 100 == 0);
    }
    node->getDetuneParam()->setValue(static_cast<float>(q % 13) * 100.0f - 600.0f);
    context->processGraph(out.get(), QUANTUM);
  }
  EXPECT_EQ(guard.allocationViolations(), 0u);
}

/// The stretcher holds tens of milliseconds of audio. Rate changes must neither wait for it to fill
/// nor drop what it holds.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectedRateChangesKeepTheAudioContinuous) {
  static constexpr float FREQUENCY = 440.0f;
  static constexpr float RATES[] = {1.0f, 1.5f, 1.0f, 4.0f, 1.0f, 0.5f, 1.0f, 1.4f, 0.8f, 1.2f};
  // A unit sine never moves further than this between two samples.
  const float maxStep = 2.0f * PI * FREQUENCY / SAMPLE_RATE;

  auto sine = makeSilentBuffer(30 * SAMPLE_RATE);
  for (size_t i = 0; i < sine->getSize(); ++i) {
    sine->getChannel(0)->span()[i] =
        static_cast<float>(std::sin(2.0 * M_PI * FREQUENCY * static_cast<double>(i) / SAMPLE_RATE));
  }
  auto *node = addNode(startWithBuffer(
      makeNodeWithOptions(/*pitchCorrection=*/true), sine, /*pitchCorrection=*/true));

  float previous = 0.0f;
  size_t silentRun = 0;
  const auto expectContinuousAt = [&](float rate, size_t quanta) {
    size_t longestSilentRun = 0;
    float largestStep = 0.0f;
    for (size_t q = 0; q < quanta; ++q) {
      fillPlaybackRateModulation(*node, rate - 1.0f);
      auto out = std::make_shared<DSPAudioBuffer>(QUANTUM, 1, static_cast<float>(SAMPLE_RATE));
      {
        AudioThreadAllocationGuard::Scope guard;
        context->processGraph(out.get(), QUANTUM);
        EXPECT_EQ(guard.allocationViolations(), 0u) << "at rate " << rate;
      }
      for (float sample : out->getChannel(0)->span()) {
        silentRun = std::abs(sample) < 1e-3f ? silentRun + 1 : 0;
        longestSilentRun = std::max(longestSilentRun, silentRun);
        largestStep = std::max(largestStep, std::abs(sample - previous));
        previous = sample;
      }
    }
    EXPECT_LE(longestSilentRun, 2u) << "after changing to rate " << rate;
    EXPECT_LE(largestStep, maxStep * 1.05f) << "after changing to rate " << rate;
  };

  for (float rate : RATES) {
    expectContinuousAt(rate, 40);
  }
  // The stretcher jumps ahead by the rate it rendered a block at but is refilled at the rate that
  // follows, so frequent drops use up what it holds.
  for (size_t quanta = 1; quanta <= 12; ++quanta) {
    for (size_t repeat = 0; repeat < 10; ++repeat) {
      expectContinuousAt(4.0f, quanta);
      expectContinuousAt(1.0f, 13 - quanta);
    }
  }
}

/// The stretcher stays in use after a return to rate 1, so the end of the buffer has to be
/// played out of it as well.
TEST_F(AudioBufferSourceNodeTest, PitchCorrectedSourceBackAtUnityRateIsHeardToItsEnd) {
  static constexpr size_t BUFFER_FRAMES = 100 * QUANTUM;
  static constexpr size_t STRETCHED_QUANTA = 20;
  // Each quantum at rate 1.5 plays half a quantum of the buffer more than it renders.
  static constexpr double EXPECTED_FRAMES = BUFFER_FRAMES - STRETCHED_QUANTA * QUANTUM / 2.0;

  auto *node = addLevelNode(BUFFER_FRAMES);
  const auto rendered = renderToEnd(*node, 200, [](size_t q) {
    return q >= STRETCHED_QUANTA && q < 2 * STRETCHED_QUANTA ? 1.5f : 1.0f;
  });

  EXPECT_TRUE(node->isFinished());
  EXPECT_NEAR(countHeard(rendered), EXPECTED_FRAMES, QUANTUM);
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
  constexpr size_t DURATION_FRAMES = 19 * QUANTUM + QUANTUM / 2;
  auto *node = addLevelNode(40 * QUANTUM);
  node->start(0.0, 0.0, static_cast<double>(DURATION_FRAMES) / SAMPLE_RATE);

  const auto rendered = renderToEnd(*node, 40, [](size_t) { return 2.0f; });

  EXPECT_TRUE(node->isFinished());
  EXPECT_NEAR(countHeard(rendered), DURATION_FRAMES / 2.0, QUANTUM);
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
  node->enablePitchCorrection(1);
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

/// Spec: playback only loops once it has entered the loop, so what comes before it is heard first.
TEST_F(AudioBufferSourceNodeTest, WhatComesBeforeTheLoopIsPlayedOnce) {
  static constexpr int LOOP_START_FRAME = 200;
  static constexpr int LOOP_END_FRAME = 300;
  for (const bool pitchCorrection : {false, true}) {
    for (const float rate : {0.5f, 1.0f, 2.0f}) {
      if (pitchCorrection && rate != 1.0f) {
        continue; // Splices move the samples; the positions below cover it.
      }
      SCOPED_TRACE(::testing::Message() << rate << (pitchCorrection ? ", pitch corrected" : ""));
      auto *node = addNode(startWithBuffer(
          makeNodeWithOptions(pitchCorrection), makeRampBuffer(500), pitchCorrection));
      node->setLoopStart(static_cast<double>(LOOP_START_FRAME) / SAMPLE_RATE);
      node->setLoopEnd(static_cast<double>(LOOP_END_FRAME) / SAMPLE_RATE);
      node->setLoop(true);

      const auto rendered = renderToEnd(*node, 10, [&](size_t) { return rate; });
      node->stop(0.0);
      processGraph();

      double expected = 0.0;
      for (size_t i = 0; i < rendered.size(); ++i) {
        // Between the last frame of the loop and its first one, the ramp is interpolated down.
        if (expected <= LOOP_END_FRAME - 1) {
          ASSERT_NEAR(rendered[i], expected, 1e-3) << "frame " << i;
        }
        expected += rate;
        if (expected >= LOOP_END_FRAME) {
          expected -= LOOP_END_FRAME - LOOP_START_FRAME;
        }
      }
    }
  }
}

/// With pitch correction the loop is read ahead of what is heard, so a loop change goes back to before
/// it.
TEST_F(AudioBufferSourceNodeTest, LoopChangedWhilePlayingTowardsItIsStillEnteredFromTheFront) {
  static constexpr double LOOP_START_FRAME = 60.0 * QUANTUM;
  static constexpr float RATE = 1.5f;
  // Loops longer and shorter than what is read ahead: a short one has wrapped several times by then.
  for (const double loopLength : {30.0 * QUANTUM, 4.0 * QUANTUM}) {
    for (const size_t changeAt : {16, 20, 24, 28, 32, 36, 39}) { // it is entered at 40
      SCOPED_TRACE(::testing::Message() << loopLength << " frames, changed at " << changeAt);
      auto *node = addLevelNode(200 * QUANTUM);
      node->setLoopStart(LOOP_START_FRAME / SAMPLE_RATE);
      node->setLoopEnd((LOOP_START_FRAME + loopLength / 2.0) / SAMPLE_RATE);
      node->setLoop(true);

      double expectedFrame = 0.0;
      for (size_t q = 0; q < 100; ++q) {
        if (q == changeAt) {
          node->setLoopEnd((LOOP_START_FRAME + loopLength) / SAMPLE_RATE);
        }
        renderQuantumWithModulation(*node, RATE - 1.0f);
        expectedFrame += RATE * QUANTUM;
        if (expectedFrame >= LOOP_START_FRAME + loopLength) {
          expectedFrame -= loopLength;
        }
        // At the wrap itself either end of the loop is right.
        const double difference =
            std::abs(node->getCurrentPosition() * SAMPLE_RATE - expectedFrame);
        ASSERT_LE(std::min(difference, std::abs(loopLength - difference)), 2.0) << "quantum " << q;
      }
      node->stop(0.0);
      processGraph();
    }
  }
}

/// Spec: a speed of 0 holds the sample. Pitch correction has no single one to hold, so it is silent.
TEST_F(AudioBufferSourceNodeTest, SpeedZeroHoldsThePlace) {
  for (const bool pitchCorrection : {false, true}) {
    SCOPED_TRACE(pitchCorrection);
    auto *node = addNode(startWithBuffer(
        makeNodeWithOptions(pitchCorrection), makeRampBuffer(4 * QUANTUM), pitchCorrection));
    const auto rendered = renderToEnd(*node, 3, [](size_t q) { return q == 1 ? 0.0f : 1.0f; });
    const float held = pitchCorrection ? 0.0f : static_cast<float>(QUANTUM);
    for (size_t i = 0; i < QUANTUM; ++i) {
      ASSERT_EQ(rendered[QUANTUM + i], held);
      ASSERT_NEAR(rendered[2 * QUANTUM + i], static_cast<float>(QUANTUM + i), 1e-2f);
    }
    node->stop(0.0);
    processGraph();
  }
}

/// Spec: a loop played backwards from before it starts at its start.
TEST_F(AudioBufferSourceNodeTest, PlayingBackwardsFromBeforeTheLoopStartsAtLoopStart) {
  constexpr int LOOP_START_FRAME = 20;
  constexpr int LOOP_END_FRAME = 50;
  auto *node = addNode(startWithBuffer(
      makeNodeWithOptions(/*pitchCorrection=*/false),
      makeRampBuffer(QUANTUM),
      /*pitchCorrection=*/false));
  node->setLoopStart(static_cast<double>(LOOP_START_FRAME) / SAMPLE_RATE);
  node->setLoopEnd(static_cast<double>(LOOP_END_FRAME) / SAMPLE_RATE);
  node->setLoop(true);

  int expected = LOOP_START_FRAME;
  for (const float sample : renderToEnd(*node, 2, [](size_t) { return -1.0f; })) {
    ASSERT_EQ(sample, static_cast<float>(expected));
    expected = expected == LOOP_START_FRAME ? LOOP_END_FRAME - 1 : expected - 1;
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

    EXPECT_DOUBLE_EQ(node->getCurrentPosition(), static_cast<double>(OFFSET_FRAMES) / SAMPLE_RATE);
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
  EXPECT_DOUBLE_EQ(node->getCurrentPosition(), static_cast<double>(RATE) * QUANTUM / SAMPLE_RATE);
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
