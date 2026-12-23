#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/effects/StereoPannerNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/RenderQuantumTestUtils.h>
#include <memory>

namespace audioapi {

// NOLINTBEGIN

class StereoPannerTest : public ::testing::Test {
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

class TestableStereoPannerNode : public StereoPannerNode {
 public:
  explicit TestableStereoPannerNode(std::shared_ptr<BaseAudioContext> context)
      : StereoPannerNode(context->getSampleRate(), StereoPannerOptions()) {}

  void setPanParam(float value) {
    getPanParam()->setValue(value);
  }

  void setInputBuffer(const std::shared_ptr<DSPAudioBuffer> &input) {
    audioBuffer_ = input;
  }

  void processNode(const RenderQuantum &quantum) override {
    StereoPannerNode::processNode(quantum);
  }
};

TEST_F(StereoPannerTest, StereoPannerCanBeCreated) {
  auto panner = std::make_shared<StereoPannerNode>(context->getSampleRate(), StereoPannerOptions());
  ASSERT_NE(panner, nullptr);
}

TEST_F(StereoPannerTest, PanModulatesInputMonoCorrectly) {
  static constexpr float PAN_VALUE = 0.5;
  static constexpr int FRAMES_TO_PROCESS = 4;
  auto panNode = TestableStereoPannerNode(context);
  panNode.setPanParam(PAN_VALUE);

  auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 1, sampleRate);
  for (size_t i = 0; i < buffer->getSize(); ++i) {
    (*buffer->getChannelByType(ChannelType::LEFT))[i] = i + 1;
  }

  panNode.setInputBuffer(buffer);
  panNode.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  auto resultBuffer = panNode.getOutputBuffer();
  // x = (0.5 + 1) / 2 = 0.75
  // gainL = cos(x * (π / 2)) = cos(0.75 * (π / 2)) = 0.38268343236508984
  // gainR = sin(x * (π / 2)) = sin(0.75 * (π / 2)) = 0.9238795325112867
  for (size_t i = 0; i < FRAMES_TO_PROCESS; ++i) {
    EXPECT_NEAR(
        (*resultBuffer->getChannelByType(ChannelType::LEFT))[i],
        (i + 1) * 0.38268343236508984,
        1e-4);
    EXPECT_NEAR(
        (*resultBuffer->getChannelByType(ChannelType::RIGHT))[i],
        (i + 1) * 0.9238795325112867,
        1e-4);
  }
}

TEST_F(StereoPannerTest, PanModulatesInputStereoCorrectlyWithNegativePan) {
  static constexpr float PAN_VALUE = -0.5;
  static constexpr int FRAMES_TO_PROCESS = 4;
  auto panNode = TestableStereoPannerNode(context);
  panNode.setPanParam(PAN_VALUE);

  auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 2, sampleRate);
  for (size_t i = 0; i < buffer->getSize(); ++i) {
    (*buffer->getChannelByType(ChannelType::LEFT))[i] = i + 1;
    (*buffer->getChannelByType(ChannelType::RIGHT))[i] = i + 1;
  }

  panNode.setInputBuffer(buffer);
  panNode.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  auto resultBuffer = panNode.getOutputBuffer();
  // x = -0.5 + 1 = 0.5
  // gainL = cos(x * (π / 2)) = cos(0.5 * (π / 2)) = 0.7071067811865476
  // gainR = sin(x * (π / 2)) = sin(0.5 * (π / 2)) = 0.7071067811865476
  for (size_t i = 0; i < FRAMES_TO_PROCESS; ++i) {
    EXPECT_NEAR(
        (*resultBuffer->getChannelByType(ChannelType::LEFT))[i],
        (i + 1) + (i + 1) * 0.7071067811865476,
        1e-4);
    EXPECT_NEAR(
        (*resultBuffer->getChannelByType(ChannelType::RIGHT))[i],
        (i + 1) * 0.7071067811865476,
        1e-4);
  }
}

TEST_F(StereoPannerTest, PanModulatesInputStereoCorrectlyWithPositivePan) {
  static constexpr float PAN_VALUE = 0.75;
  static constexpr int FRAMES_TO_PROCESS = 4;
  auto panNode = TestableStereoPannerNode(context);
  panNode.setPanParam(PAN_VALUE);

  auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 2, sampleRate);
  for (size_t i = 0; i < buffer->getSize(); ++i) {
    (*buffer->getChannelByType(ChannelType::LEFT))[i] = i + 1;
    (*buffer->getChannelByType(ChannelType::RIGHT))[i] = i + 1;
  }

  panNode.setInputBuffer(buffer);
  panNode.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  auto resultBuffer = panNode.getOutputBuffer();
  // x = 0.75
  // gainL = cos(x * (π / 2)) = cos(0.75 * (π / 2)) = 0.38268343236508984
  // gainR = sin(x * (π / 2)) = sin(0.75 * (π / 2)) = 0.9238795325112867
  for (size_t i = 0; i < FRAMES_TO_PROCESS; ++i) {
    EXPECT_NEAR(
        (*resultBuffer->getChannelByType(ChannelType::LEFT))[i],
        (i + 1) * 0.38268343236508984,
        1e-4);
    EXPECT_NEAR(
        (*resultBuffer->getChannelByType(ChannelType::RIGHT))[i],
        (i + 1) + (i + 1) * 0.9238795325112867,
        1e-4);
  }
}

// NOLINTEND

} // namespace audioapi
