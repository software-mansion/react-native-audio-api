#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/effects/WaveShaperNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/core/types/OverSampleType.h>
#include <audioapi/utils/AudioThreadAllocationGuard.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/RenderQuantumTestUtils.h>
#include <memory>
#include <utility>

namespace audioapi {

// NOLINTBEGIN

class WaveShaperNodeTest : public ::testing::Test {
 protected:
  std::shared_ptr<test::MockEventDispatcher> eventDispatcher;
  std::shared_ptr<OfflineAudioContext> context;
  static constexpr int sampleRate = 44100;

  void SetUp() override {
    eventDispatcher = std::make_shared<test::MockEventDispatcher>();
    context = std::make_shared<OfflineAudioContext>(2, 5 * sampleRate, sampleRate, eventDispatcher);
  }
};

class TestableWaveShaperNode : public WaveShaperNode {
 public:
  explicit TestableWaveShaperNode(std::shared_ptr<BaseAudioContext> context)
      : WaveShaperNode(context->getSampleRate(), WaveShaperOptions()) {
    testCurve_ = std::make_shared<AudioArray>(3);
    auto data = testCurve_->span();
    data[0] = -2.0f;
    data[1] = 0.0f;
    data[2] = 2.0f;
  }

  void setInputBuffer(const std::shared_ptr<DSPAudioBuffer> &input) {
    audioBuffer_ = input;
  }

  void processNode(const RenderQuantum &quantum) override {
    WaveShaperNode::processNode(quantum);
  }

  std::shared_ptr<AudioArray> testCurve_;
};

TEST_F(WaveShaperNodeTest, WaveShaperNodeCanBeCreated) {
  auto waveShaper = std::make_shared<WaveShaperNode>(context->getSampleRate(), WaveShaperOptions());
  ASSERT_NE(waveShaper, nullptr);
}

TEST_F(WaveShaperNodeTest, NullCanBeAsignedToCurve) {
  auto waveShaper = std::make_shared<WaveShaperNode>(context->getSampleRate(), WaveShaperOptions());
  ASSERT_NO_THROW(waveShaper->setCurve(nullptr, *context->getDisposer()));
}

// JS may release a curve before the audio thread replaces it, leaving the swap with the curve's
// last reference: the disposer must free it, not the audio thread.
TEST_F(WaveShaperNodeTest, ReplacingTheCurveFreesNothingOnTheAudioThread) {
  if (!test::AudioThreadAllocationGuard::isEnabled()) {
    GTEST_SKIP() << "allocation tracking is off under sanitizers";
  }
  WaveShaperOptions options;
  options.curve = std::make_shared<AudioArray>(1024);
  auto waveShaper = std::make_shared<WaveShaperNode>(context->getSampleRate(), options);
  options.curve.reset();
  auto replacement = std::make_shared<AudioArray>(1024);

  size_t violations = 0;
  {
    test::AudioThreadAllocationGuard::Scope guard;
    waveShaper->setCurve(std::move(replacement), *context->getDisposer());
    violations = guard.allocationViolations();
  }
  EXPECT_EQ(violations, 0u);
}

TEST_F(WaveShaperNodeTest, NoneOverSamplingProcessesCorrectly) {
  static constexpr int FRAMES_TO_PROCESS = 5;
  auto waveShaper = std::make_shared<TestableWaveShaperNode>(context);
  waveShaper->setOversample(std::make_unique<OversampleUpdate>(), *context->getDisposer());
  waveShaper->setCurve(waveShaper->testCurve_, *context->getDisposer());

  auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 1, sampleRate);
  for (size_t i = 0; i < buffer->getSize(); ++i) {
    (*buffer->getChannel(0))[i] = -1.0f + i * 0.5f;
  }

  waveShaper->setInputBuffer(buffer);
  waveShaper->processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  auto resultBuffer = waveShaper->getOutputBuffer();
  auto curveData = waveShaper->testCurve_->span();
  auto resultData = resultBuffer->getChannel(0)->span();

  EXPECT_FLOAT_EQ(resultData[0], curveData[0]);
  EXPECT_FLOAT_EQ(resultData[1], -1.0f);
  EXPECT_FLOAT_EQ(resultData[2], 0.0f);
  EXPECT_FLOAT_EQ(resultData[3], 1.0f);
  EXPECT_FLOAT_EQ(resultData[4], curveData[2]);
}

// NOLINTEND

} // namespace audioapi
