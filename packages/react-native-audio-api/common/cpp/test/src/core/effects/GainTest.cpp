#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/RenderQuantumTestUtils.h>
#include <cmath>
#include <memory>

namespace audioapi {

// NOLINTBEGIN

class GainTest : public ::testing::Test {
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

class TestableGainNode : public GainNode {
 public:
  explicit TestableGainNode(std::shared_ptr<BaseAudioContext> context)
      : GainNode(context->getSampleRate(), GainOptions()) {}

  void setGainParam(float value) {
    getGainParam()->setValue(value);
  }

  void setInputBuffer(const std::shared_ptr<DSPAudioBuffer> &input) {
    audioBuffer_ = input;
  }

  void processNode(const RenderQuantum &quantum) override {
    GainNode::processNode(quantum);
  }
};

TEST_F(GainTest, GainCanBeCreated) {
  auto gain = std::make_shared<GainNode>(context->getSampleRate(), GainOptions());
  ASSERT_NE(gain, nullptr);
}

TEST_F(GainTest, GainModulatesVolumeCorrectly) {
  static constexpr float GAIN_VALUE = 0.5f;
  static constexpr int FRAMES_TO_PROCESS = 4;
  auto gainNode = TestableGainNode(context);
  gainNode.setGainParam(GAIN_VALUE);

  auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 1, sampleRate);
  for (size_t i = 0; i < buffer->getSize(); ++i) {
    (*buffer->getChannel(0))[i] = i + 1;
  }

  gainNode.setInputBuffer(buffer);
  gainNode.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  auto resultBuffer = gainNode.getOutputBuffer();
  for (size_t i = 0; i < FRAMES_TO_PROCESS; ++i) {
    EXPECT_FLOAT_EQ((*resultBuffer->getChannel(0))[i], (i + 1) * GAIN_VALUE);
  }
}

TEST_F(GainTest, GainModulatesVolumeCorrectlyMultiChannel) {
  static constexpr float GAIN_VALUE = 0.5f;
  static constexpr int FRAMES_TO_PROCESS = 4;
  auto gainNode = TestableGainNode(context);
  gainNode.setGainParam(GAIN_VALUE);

  auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 2, sampleRate);
  for (size_t i = 0; i < buffer->getSize(); ++i) {
    (*buffer->getChannel(0))[i] = i + 1;
    (*buffer->getChannel(1))[i] = -i - 1;
  }

  gainNode.setInputBuffer(buffer);
  gainNode.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  auto resultBuffer = gainNode.getOutputBuffer();
  for (size_t i = 0; i < FRAMES_TO_PROCESS; ++i) {
    EXPECT_FLOAT_EQ((*resultBuffer->getChannel(0))[i], (i + 1) * GAIN_VALUE);
    EXPECT_FLOAT_EQ((*resultBuffer->getChannel(1))[i], (-i - 1) * GAIN_VALUE);
  }
}

TEST_F(GainTest, UnityGainLeavesInputUntouched) {
  static constexpr int FRAMES_TO_PROCESS = 4;
  auto gainNode = TestableGainNode(context);

  auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 1, sampleRate);
  for (size_t i = 0; i < buffer->getSize(); ++i) {
    (*buffer->getChannel(0))[i] = 0.1f * static_cast<float>(i + 1);
  }

  gainNode.setInputBuffer(buffer);
  gainNode.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  for (size_t i = 0; i < FRAMES_TO_PROCESS; ++i) {
    EXPECT_EQ((*buffer->getChannel(0))[i], 0.1f * static_cast<float>(i + 1));
  }
}

TEST_F(GainTest, SettledGainStillAppliesModulation) {
  static constexpr int FRAMES_TO_PROCESS = 4;
  auto gainNode = TestableGainNode(context);
  gainNode.setGainParam(0.0f);

  auto param = gainNode.getGainParam();
  auto modulation = param->getInputBuffer()->getChannel(0)->span();
  for (int i = 0; i < FRAMES_TO_PROCESS; ++i) {
    modulation[i] = 0.5f;
  }
  param->markModulated();

  auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 1, sampleRate);
  for (size_t i = 0; i < buffer->getSize(); ++i) {
    (*buffer->getChannel(0))[i] = i + 1;
  }

  gainNode.setInputBuffer(buffer);
  gainNode.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  for (size_t i = 0; i < FRAMES_TO_PROCESS; ++i) {
    EXPECT_FLOAT_EQ((*buffer->getChannel(0))[i], (i + 1) * 0.5f);
  }
}

TEST_F(GainTest, AutomatedGainMatchesBeforeAndAfterSettling) {
  static constexpr int FRAMES_TO_PROCESS = 4;
  auto gainNode = TestableGainNode(context);
  gainNode.getGainParam()->setValueAtTime(0.25f, 0.0);

  // The first quantum runs the full path, the second the settled one.
  for (int quantum = 0; quantum < 2; ++quantum) {
    auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 1, sampleRate);
    for (size_t i = 0; i < buffer->getSize(); ++i) {
      (*buffer->getChannel(0))[i] = i + 1;
    }
    if (quantum == 1) {
      ASSERT_TRUE(gainNode.getGainParam()
                      ->settledValueAt(test::nextQuantumOf(*context, FRAMES_TO_PROCESS))
                      .has_value());
    }
    gainNode.setInputBuffer(buffer);
    gainNode.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
    for (size_t i = 0; i < FRAMES_TO_PROCESS; ++i) {
      EXPECT_EQ((*buffer->getChannel(0))[i], (i + 1) * 0.25f);
    }

    // processNode alone does not tick the clock; processGraph does.
    auto clockBuffer = std::make_shared<DSPAudioBuffer>(FRAMES_TO_PROCESS, 1, sampleRate);
    context->processGraph(clockBuffer.get(), FRAMES_TO_PROCESS);
  }
}

TEST_F(GainTest, SettledNegativeZeroGainMatchesARatePath) {
  static constexpr int FRAMES_TO_PROCESS = 4;
  auto gainNode = TestableGainNode(context);
  gainNode.setGainParam(-0.0f);

  auto buffer = std::make_shared<audioapi::DSPAudioBuffer>(FRAMES_TO_PROCESS, 1, sampleRate);
  for (size_t i = 0; i < buffer->getSize(); ++i) {
    (*buffer->getChannel(0))[i] = i + 1;
  }

  gainNode.setInputBuffer(buffer);
  gainNode.processNode(test::nextQuantumOf(*context, FRAMES_TO_PROCESS));
  for (size_t i = 0; i < FRAMES_TO_PROCESS; ++i) {
    EXPECT_FALSE(std::signbit((*buffer->getChannel(0))[i]));
  }
}

// NOLINTEND

} // namespace audioapi
