#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/LinearStretcher.h>
#include <gtest/gtest.h>

namespace audioapi::dsp {

// NOLINTBEGIN

namespace {

constexpr size_t BLOCK = RENDER_QUANTUM_SIZE;
constexpr float SAMPLE_RATE = 48000.0F;

/// Feeds a stereo ramp whose frame n holds n (negated on the second channel), so an output sample
/// is the stream position it was read at.
class LinearStretcherTest : public ::testing::Test {
 protected:
  LinearStretcher stretcher;
  DSPAudioBuffer input{8 * BLOCK, 2, SAMPLE_RATE};
  DSPAudioBuffer output{BLOCK, 2, SAMPLE_RATE};
  size_t nextFrame = 0;

  void process(size_t inputFrames, float rate) {
    for (size_t i = 0; i < inputFrames; ++i) {
      (*input.getChannel(0))[i] = static_cast<float>(nextFrame + i);
      (*input.getChannel(1))[i] = -static_cast<float>(nextFrame + i);
    }
    nextFrame += inputFrames;
    stretcher.process(input, inputFrames, output, BLOCK, rate);
  }
};

TEST_F(LinearStretcherTest, StepsByTheRateAcrossBlocks) {
  for (const float rate : {0.3F, 0.5F, 1.0F, 1.7F, 4.0F}) {
    SCOPED_TRACE(rate);
    stretcher.reset();
    nextFrame = 0;
    for (size_t block = 0; block < 8; ++block) {
      process(stretcher.getRequiredInputFrames(BLOCK, rate), rate);
      for (size_t i = 0; i < BLOCK; ++i) {
        const double expected = static_cast<double>(rate) * static_cast<double>(block * BLOCK + i);
        ASSERT_NEAR((*output.getChannel(0))[i], expected, 1e-2) << "block " << block << " at " << i;
        ASSERT_EQ((*output.getChannel(1))[i], -(*output.getChannel(0))[i]);
      }
    }
  }
}

TEST_F(LinearStretcherTest, HoldsTheLastFrameWhenInputRunsShort) {
  process(10, 1.0F);

  EXPECT_EQ((*output.getChannel(0))[9], 9.0F);
  EXPECT_EQ((*output.getChannel(0))[BLOCK - 1], 9.0F);
}

TEST_F(LinearStretcherTest, BlockWithoutInputIsSilentAndKeepsThePosition) {
  process(stretcher.getRequiredInputFrames(BLOCK, 1.0F), 1.0F);
  process(0, 1.0F);
  EXPECT_EQ((*output.getChannel(0))[0], 0.0F);
  EXPECT_EQ((*output.getChannel(0))[BLOCK - 1], 0.0F);

  process(stretcher.getRequiredInputFrames(BLOCK, 1.0F), 1.0F);
  EXPECT_EQ((*output.getChannel(0))[0], static_cast<float>(BLOCK));
}

TEST_F(LinearStretcherTest, DrainPlaysTheFrameReadAheadOnce) {
  process(stretcher.getRequiredInputFrames(BLOCK, 1.0F), 1.0F);

  EXPECT_EQ(stretcher.drainOutput(output, BLOCK, 1.0F), 1U);
  EXPECT_EQ((*output.getChannel(0))[0], static_cast<float>(BLOCK));
  EXPECT_EQ(stretcher.drainOutput(output, BLOCK, 1.0F), 0U);
}

TEST_F(LinearStretcherTest, ResetForgetsEarlierInput) {
  process(stretcher.getRequiredInputFrames(BLOCK, 0.5F), 0.5F);
  stretcher.reset();
  EXPECT_EQ(stretcher.drainOutput(output, BLOCK, 0.5F), 0U);

  const auto firstFrame = static_cast<float>(nextFrame);
  process(stretcher.getRequiredInputFrames(BLOCK, 0.5F), 0.5F);
  EXPECT_EQ((*output.getChannel(0))[0], firstFrame);
}

} // namespace

// NOLINTEND

} // namespace audioapi::dsp
