#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/effects/BiquadFilterNode.h>
#include <audioapi/core/effects/ConvolverNode.h>
#include <audioapi/core/effects/DelayNode.h>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/core/effects/StereoPannerNode.h>
#include <audioapi/core/sources/ConstantSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/RenderQuantumTestUtils.h>

#include <memory>
#include <utility>
#include <vector>

namespace audioapi {

// NOLINTBEGIN

namespace {

constexpr int kQuantum = 128;
constexpr int kSampleRate = 44100;

// Builds a single-channel buffer that is either fully silent or filled with
// a constant non-zero value.
std::shared_ptr<DSPAudioBuffer> makeBuffer(bool nonZero, int channels = 2) {
  auto buf = std::make_shared<DSPAudioBuffer>(kQuantum, channels, kSampleRate);
  if (nonZero) {
    for (int c = 0; c < channels; ++c) {
      for (size_t i = 0; i < buf->getSize(); ++i) {
        (*buf->getChannel(c))[i] = 0.5f;
      }
    }
  } else {
    buf->zero();
  }
  return buf;
}

// Test harness exposing `processInputs` and the protected tail-state fields
// so we can drive and inspect the state machine deterministically.
template <typename NodeT>
class TailHarness : public NodeT {
 public:
  using NodeT::NodeT;

  // Hand-built equivalent of `process(inputs, n)` that does not require a
  // full graph: forwards a vector of raw buffer pointers straight into the
  // base-class `processInputs`. The mixing path uses these as inputs.
  void runQuantum(const RenderQuantum &quantum, const std::vector<const DSPAudioBuffer *> &inputs) {
    this->processInputs(quantum, inputs);
  }

  AudioNode::TailState tailState() const {
    return this->tailState_;
  }
  int tailFramesRemaining() const {
    return this->tailFramesRemaining_;
  }
  int computeTail() const {
    return this->computeTailFrames();
  }
  using NodeT::canBeDestructed;
  using NodeT::isProcessable;
};

class TailProcessingTest : public ::testing::Test {
 protected:
  std::shared_ptr<test::MockEventDispatcher> eventDispatcher;
  std::shared_ptr<OfflineAudioContext> context;
  std::shared_ptr<AudioDestinationNode> destination;

  void SetUp() override {
    eventDispatcher = std::make_shared<test::MockEventDispatcher>();
    context =
        std::make_shared<OfflineAudioContext>(2, 5 * kSampleRate, kSampleRate, eventDispatcher);
    destination = std::make_shared<AudioDestinationNode>(context->getSampleRate());
  }
};

// ─── BiquadFilter ─────────────────────────────────────────────────────────

TEST_F(TailProcessingTest, BiquadFilterDeclaresTailProcessing) {
  BiquadFilterOptions opts{};
  EXPECT_TRUE(opts.requiresTailProcessing);

  auto biquad = std::make_shared<BiquadFilterNode>(context->getSampleRate(), opts);
  EXPECT_TRUE(biquad->requiresTailProcessing());
}

TEST_F(TailProcessingTest, BiquadFilterStartsActiveAndStaysSoUnderInput) {
  TailHarness<BiquadFilterNode> biquad(context->getSampleRate(), BiquadFilterOptions());

  auto nonSilent = makeBuffer(/*nonZero=*/true);
  std::vector<const DSPAudioBuffer *> inputs{nonSilent.get()};

  EXPECT_EQ(biquad.tailState(), AudioNode::TailState::FINISHED);

  for (int q = 0; q < 4; ++q) {
    biquad.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), inputs);
  }

  EXPECT_EQ(biquad.tailState(), AudioNode::TailState::ACTIVE);
  EXPECT_TRUE(biquad.isProcessable());
  EXPECT_FALSE(biquad.canBeDestructed()) << "An ACTIVE tail-bearing node must not be destructible";
}

TEST_F(TailProcessingTest, BiquadFilterDrainsTailAfterInputGoesSilent) {
  TailHarness<BiquadFilterNode> biquad(context->getSampleRate(), BiquadFilterOptions());

  auto nonSilent = makeBuffer(/*nonZero=*/true);
  auto silent = makeBuffer(/*nonZero=*/false);

  // One non-silent quantum primes the filter coefficients (lastA2_).
  biquad.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {nonSilent.get()});
  ASSERT_EQ(biquad.tailState(), AudioNode::TailState::ACTIVE);

  // First silent quantum signals stop and seeds the countdown.
  biquad.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {silent.get()});
  EXPECT_EQ(biquad.tailState(), AudioNode::TailState::SIGNALLED_TO_STOP);
  const int initialTail = biquad.tailFramesRemaining();
  EXPECT_GT(initialTail, 0);

  // The countdown decreases by `kQuantum` per silent quantum.
  biquad.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {silent.get()});
  if (biquad.tailState() == AudioNode::TailState::SIGNALLED_TO_STOP) {
    EXPECT_LE(biquad.tailFramesRemaining(), initialTail - kQuantum);
  }

  // Drain the rest until FINISHED.
  for (int q = 0; q < 1000 && biquad.tailState() != AudioNode::TailState::FINISHED; ++q) {
    biquad.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {silent.get()});
  }
  EXPECT_EQ(biquad.tailState(), AudioNode::TailState::FINISHED);
  EXPECT_TRUE(biquad.canBeDestructed());
  // Once finished and downstream is gone, isProcessable() falls back to the
  // base GraphObject rule (NOT_PROCESSABLE by default).
  EXPECT_FALSE(biquad.isProcessable());
}

TEST_F(TailProcessingTest, BiquadFilterReArmsOnNewInput) {
  TailHarness<BiquadFilterNode> biquad(context->getSampleRate(), BiquadFilterOptions());

  auto nonSilent = makeBuffer(/*nonZero=*/true);
  auto silent = makeBuffer(/*nonZero=*/false);

  biquad.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {nonSilent.get()});
  biquad.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {silent.get()});
  ASSERT_EQ(biquad.tailState(), AudioNode::TailState::SIGNALLED_TO_STOP);

  // A non-silent quantum should restore ACTIVE and reset the counter.
  biquad.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {nonSilent.get()});
  EXPECT_EQ(biquad.tailState(), AudioNode::TailState::ACTIVE);
  EXPECT_EQ(biquad.tailFramesRemaining(), 0);
}

TEST_F(TailProcessingTest, BiquadFilterTailLengthFollowsCoefficients) {
  TailHarness<BiquadFilterNode> biquad(context->getSampleRate(), BiquadFilterOptions());

  // Without ever running processNode, lastA2_ is 0 → tail is 0 frames.
  EXPECT_EQ(biquad.computeTail(), 0);

  // After processing one quantum of audio the coefficients are populated and
  // the tail length should be a positive, finite number of frames bounded
  // by the 0.5-second cap.
  auto nonSilent = makeBuffer(/*nonZero=*/true);
  biquad.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {nonSilent.get()});

  const int tail = biquad.computeTail();
  EXPECT_GE(tail, 0);
  EXPECT_LE(tail, static_cast<int>(0.5f * kSampleRate));
}

// ─── DelayNode ────────────────────────────────────────────────────────────

TEST_F(TailProcessingTest, DelayDeclaresTailProcessing) {
  DelayOptions opts{};
  opts.maxDelayTime = 0.25f;
  auto delayNode = std::make_shared<DelayNode>(context->getSampleRate(), opts);

  EXPECT_TRUE(delayNode->requiresTailProcessing());
}

TEST_F(TailProcessingTest, DelayDrainsTailAfterInputSilences) {
  DelayOptions opts{};
  opts.maxDelayTime = (10.0f * kQuantum) / kSampleRate; // 10 quanta of tail
  TailHarness<DelayNode> delay(context->getSampleRate(), opts);

  auto nonSilent = makeBuffer(/*nonZero=*/true);
  auto silent = makeBuffer(/*nonZero=*/false);

  delay.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {nonSilent.get()});
  ASSERT_EQ(delay.tailState(), AudioNode::TailState::ACTIVE);

  // First silent quantum starts the countdown of ~10 quanta.
  delay.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {silent.get()});
  ASSERT_EQ(delay.tailState(), AudioNode::TailState::SIGNALLED_TO_STOP);
  EXPECT_GT(delay.tailFramesRemaining(), 0);
  EXPECT_LE(delay.tailFramesRemaining(), 10 * kQuantum);

  for (int q = 0; q < 64 && delay.tailState() != AudioNode::TailState::FINISHED; ++q) {
    delay.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {silent.get()});
  }
  EXPECT_EQ(delay.tailState(), AudioNode::TailState::FINISHED);
  EXPECT_TRUE(delay.canBeDestructed());
}

// ─── ConvolverNode ────────────────────────────────────────────────────────

TEST_F(TailProcessingTest, ConvolverDeclaresTailProcessing) {
  ConvolverOptions opts{};
  EXPECT_TRUE(opts.requiresTailProcessing);

  auto conv = std::make_shared<ConvolverNode>(context->getSampleRate(), opts);
  EXPECT_TRUE(conv->requiresTailProcessing());
}

TEST_F(TailProcessingTest, ConvolverWithoutBufferHasZeroTail) {
  TailHarness<ConvolverNode> conv(context->getSampleRate(), ConvolverOptions());

  // No IR loaded yet → no tail, regardless of input history.
  EXPECT_EQ(conv.computeTail(), 0);

  auto nonSilent = makeBuffer(/*nonZero=*/true);
  auto silent = makeBuffer(/*nonZero=*/false);
  conv.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {nonSilent.get()});
  conv.runQuantum(test::nextQuantumOf(*context, RENDER_QUANTUM_SIZE), {silent.get()});

  // SIGNALLED_TO_STOP with a 0-frame countdown collapses to FINISHED in the
  // same quantum.
  EXPECT_EQ(conv.tailState(), AudioNode::TailState::FINISHED);
  EXPECT_TRUE(conv.canBeDestructed());
}

TEST_F(TailProcessingTest, ConvolverTailLengthEqualsIRLength) {
  TailHarness<ConvolverNode> conv(context->getSampleRate(), ConvolverOptions());

  // Build a minimal IR buffer. We deliberately avoid constructing real
  // convolvers/threadpool/internal buffers: setBuffer only reads the IR's
  // length and resets tail bookkeeping — the convolution path (processNode)
  // is not exercised here.
  constexpr size_t kIrFrames = 2048;
  auto ir = std::make_shared<AudioBuffer>(kIrFrames, 1, kSampleRate);

  conv.setBuffer(
      ir,
      /*convolvers=*/{},
      /*threadPool=*/nullptr,
      /*internalBuffer=*/nullptr,
      /*intermediateBuffer=*/nullptr,
      /*scaleFactor=*/1.0f,
      *context->getDisposer());

  EXPECT_EQ(conv.computeTail(), static_cast<int>(kIrFrames));

  // setBuffer must also re-arm the tail state machine.
  EXPECT_EQ(conv.tailState(), AudioNode::TailState::ACTIVE);
  EXPECT_EQ(conv.tailFramesRemaining(), 0);
  EXPECT_FALSE(conv.canBeDestructed()) << "A newly-armed convolver with a tail must stay alive";

  // Swapping to a shorter IR updates the tail length on next silence.
  constexpr size_t kShorterFrames = 512;
  auto shorterIr = std::make_shared<AudioBuffer>(kShorterFrames, 1, kSampleRate);
  conv.setBuffer(shorterIr, {}, nullptr, nullptr, nullptr, 1.0f, *context->getDisposer());
  EXPECT_EQ(conv.computeTail(), static_cast<int>(kShorterFrames));
}

/// Without a tail, a node with no input only runs its param. After a disconnect its buffer still holds
/// the last audio it rendered, which must not be heard again.
TEST_F(TailProcessingTest, NodesWithoutATailOnlyRunTheirParamWhileTheyHaveNoInput) {
  constexpr size_t START = kQuantum + 50;
  constexpr size_t DISCONNECT = 3 * kQuantum;
  constexpr size_t PARAM_CHANGE = 5 * kQuantum;
  constexpr float NEW_VALUE = 0.5f;
  const auto expectSoundOnlyFromTheSource = [&](std::unique_ptr<AudioNode> node,
                                                AudioParam &param) {
    param.setValueAtTime(NEW_VALUE, static_cast<double>(PARAM_CHANGE) / kSampleRate);
    auto source = std::make_unique<ConstantSourceNode>(context, ConstantSourceOptions());
    source->start(static_cast<double>(START) / kSampleRate);
    auto graph = context->getGraph();
    auto *sourceVertex = graph->addNode(std::move(source));
    auto *nodeVertex = graph->addNode(std::move(node));
    auto *output = graph->addNode(std::make_unique<AudioDestinationNode>(context->getSampleRate()));
    ASSERT_TRUE(graph->addEdge(sourceVertex, nodeVertex).is_ok());
    ASSERT_TRUE(graph->addEdge(nodeVertex, output).is_ok());

    DSPAudioBuffer rendered(kQuantum, 2, kSampleRate);
    for (size_t frame = 0; frame < 7 * kQuantum; ++frame) {
      if (frame == DISCONNECT) {
        ASSERT_TRUE(graph->removeEdge(sourceVertex, nodeVertex).is_ok());
      }
      if (frame % kQuantum == 0) {
        context->processGraph(&rendered, kQuantum);
        EXPECT_EQ(param.getValue() == NEW_VALUE, frame >= PARAM_CHANGE) << "frame " << frame;
      }
      ASSERT_EQ(
          rendered.getChannel(0)->span()[frame % kQuantum] != 0.0f,
          frame >= START && frame < DISCONNECT)
          << "frame " << frame;
    }
  };

  {
    SCOPED_TRACE("gain");
    auto gain = std::make_unique<GainNode>(context->getSampleRate(), GainOptions());
    auto &param = *gain->getGainParam();
    expectSoundOnlyFromTheSource(std::move(gain), param);
  }
  SetUp();
  {
    SCOPED_TRACE("stereo panner");
    auto panner =
        std::make_unique<StereoPannerNode>(context->getSampleRate(), StereoPannerOptions());
    auto &param = *panner->getPanParam();
    expectSoundOnlyFromTheSource(std::move(panner), param);
  }
}

// NOLINTEND
} // namespace

} // namespace audioapi
