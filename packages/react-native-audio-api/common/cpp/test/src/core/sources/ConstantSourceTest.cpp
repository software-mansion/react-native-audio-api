#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/sources/ConstantSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/RenderQuantumTestUtils.h>
#include <memory>

namespace audioapi {

// NOLINTBEGIN

class ConstantSourceTest : public ::testing::Test {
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

class TestableConstantSourceNode : public ConstantSourceNode {
 public:
  explicit TestableConstantSourceNode(std::shared_ptr<BaseAudioContext> context)
      : ConstantSourceNode(context, ConstantSourceOptions()) {}

  void setOffsetParam(float value) {
    getOffsetParam()->setValue(value);
  }

  void processNode(const RenderQuantum &quantum) override {
    ConstantSourceNode::processNode(quantum);
  }
};

TEST_F(ConstantSourceTest, ConstantSourceRendersMonoRegardlessOfChannelCountAttribute) {
  // Spec: the constant source output is a single channel while `channelCount`
  // keeps its default of 2 and stays settable; it only describes input mixing.
  auto constantSource = std::make_shared<ConstantSourceNode>(context, ConstantSourceOptions());
  EXPECT_EQ(constantSource->getOutputBuffer()->getNumberOfChannels(), 1u);
  EXPECT_EQ(constantSource->getOutputChannelNumber(), 1u);
  EXPECT_EQ(constantSource->getChannelCount(), 2u);

  constantSource->setChannelCount(4);
  EXPECT_EQ(constantSource->getChannelCount(), 4u);
  EXPECT_EQ(constantSource->getOutputChannelNumber(), 1u);
}

TEST_F(ConstantSourceTest, ConstantSourceCanBeCreated) {
  auto constantSource = std::make_shared<ConstantSourceNode>(context, ConstantSourceOptions());
  ASSERT_NE(constantSource, nullptr);
}

TEST_F(ConstantSourceTest, ConstantSourceOutputsConstantValue) {
  static constexpr int FRAMES_TO_PROCESS = 4;

  auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 2, sampleRate);
  auto constantSource = TestableConstantSourceNode(context);
  constantSource.start(context->getCurrentTime());
  constantSource.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  auto resultBuffer = constantSource.getOutputBuffer();

  for (int i = 0; i < FRAMES_TO_PROCESS; ++i) {
    EXPECT_FLOAT_EQ((*resultBuffer->getChannel(0))[i], 1.0f);
  }

  // Advance time because the AudioParam cache key identifies the render quantum.
  context->processGraph(buffer.get(), FRAMES_TO_PROCESS);

  constantSource.setOffsetParam(0.5f);
  constantSource.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  resultBuffer = constantSource.getOutputBuffer();
  for (int i = 0; i < FRAMES_TO_PROCESS; ++i) {
    EXPECT_FLOAT_EQ((*resultBuffer->getChannel(0))[i], 0.5f);
  }
}

// NOLINTEND

} // namespace audioapi
