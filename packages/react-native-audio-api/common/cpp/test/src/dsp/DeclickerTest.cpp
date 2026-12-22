#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/Declicker.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

namespace audioapi::dsp {

// NOLINTBEGIN

namespace {

constexpr size_t BLOCK = RENDER_QUANTUM_SIZE;

class DeclickerTest : public ::testing::Test {
 protected:
  Declicker declicker;
  DSPAudioBuffer block{BLOCK, 2, 48000.0F};

  /// Fills the block with @p level, negated on the second channel.
  void fill(float level) {
    std::ranges::fill(block.getChannel(0)->span(), level);
    std::ranges::fill(block.getChannel(1)->span(), -level);
  }

  /// Expects even steps from @p previous, the last sample played, to @p target.
  void expectRamp(float previous, float target) {
    const float step = (target - previous) / static_cast<float>(BLOCK);
    for (size_t frame = 0; frame < BLOCK; ++frame) {
      const float expected = previous + step * static_cast<float>(frame + 1);
      ASSERT_NEAR((*block.getChannel(0))[frame], expected, 1e-5F) << "at frame " << frame;
      ASSERT_NEAR((*block.getChannel(1))[frame], -expected, 1e-5F) << "at frame " << frame;
    }
  }

  void expectLevel(float level) {
    for (size_t frame = 0; frame < BLOCK; ++frame) {
      ASSERT_EQ((*block.getChannel(0))[frame], level) << "at frame " << frame;
    }
  }
};

TEST_F(DeclickerTest, LeavesBlocksAloneUntilARampIsRequested) {
  fill(0.5F);
  declicker.process(block);
  fill(-0.5F);
  declicker.process(block);

  expectLevel(-0.5F);
}

TEST_F(DeclickerTest, RampsOnceFromTheLastSamplePlayed) {
  fill(0.5F);
  declicker.process(block);

  declicker.requestRamp();
  fill(-0.5F);
  declicker.process(block);
  expectRamp(0.5F, -0.5F);

  fill(1.0F);
  declicker.process(block);
  expectLevel(1.0F);
}

TEST_F(DeclickerTest, FadesOutOverOneBlockThenStaysSilent) {
  fill(0.5F);
  declicker.process(block);

  declicker.fadeOut(block);
  expectRamp(0.5F, 0.0F);
  declicker.fadeOut(block);
  expectLevel(0.0F);
}

TEST_F(DeclickerTest, FadeOutKeepsARequestedRamp) {
  declicker.requestRamp();
  declicker.fadeOut(block);

  fill(0.5F);
  declicker.process(block);

  expectRamp(0.0F, 0.5F);
}

TEST(DeclickerLongBlockTest, RampKeepsItsLengthAndLeavesTheRestAlone) {
  constexpr size_t LONG_BLOCK = 48000;
  Declicker declicker;
  DSPAudioBuffer block(LONG_BLOCK, 1, 48000.0F);
  const auto samples = block.getChannel(0)->span();
  std::ranges::fill(samples, 0.5F);
  declicker.process(block);

  declicker.requestRamp();
  std::ranges::fill(samples, -0.5F);
  declicker.process(block);
  EXPECT_GT(samples[0], 0.49F);
  EXPECT_TRUE(std::ranges::all_of(samples.subspan(Declicker::RAMP_FRAMES - 1), [](float sample) {
    return sample == -0.5F;
  }));

  declicker.fadeOut(block);
  EXPECT_LT(samples[0], -0.49F);
  EXPECT_TRUE(std::ranges::all_of(samples.subspan(Declicker::RAMP_FRAMES - 1), [](float sample) {
    return sample == 0.0F;
  }));
}

} // namespace

// NOLINTEND

} // namespace audioapi::dsp
