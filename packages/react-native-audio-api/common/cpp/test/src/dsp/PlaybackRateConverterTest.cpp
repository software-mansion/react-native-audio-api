#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/PlaybackRateConverter.h>
#include <gtest/gtest.h>

namespace audioapi::dsp {

// NOLINTBEGIN

namespace {

constexpr size_t BLOCK = RENDER_QUANTUM_SIZE;
constexpr float SAMPLE_RATE = 48000.0F;

class PlaybackRateConverterTest : public ::testing::Test {
 protected:
  PlaybackRateConverter converter;
  DSPAudioBuffer output{BLOCK, 2, SAMPLE_RATE};

  void SetUp() override {
    converter.configure(2, SAMPLE_RATE);
  }

  /// Processes a block of @p inputFrames frames holding 1, 2, 3...
  size_t process(size_t inputFrames, float rate) {
    for (size_t ch = 0; ch < 2; ++ch) {
      for (size_t i = 0; i < inputFrames; ++i) {
        (*converter.getInputBuffer().getChannel(ch))[i] = static_cast<float>(i + 1);
      }
    }
    return converter.process(inputFrames, output, BLOCK, rate);
  }
};

TEST_F(PlaybackRateConverterTest, PassthroughCopiesTheInputAndSilencesTheRest) {
  EXPECT_FALSE(converter.updateMode(1.0F, true));
  EXPECT_EQ(converter.getRequiredInputFrames(BLOCK, 1.0F), BLOCK);

  EXPECT_EQ(process(100, 1.0F), 100U);

  for (size_t i = 0; i < BLOCK; ++i) {
    ASSERT_EQ((*output.getChannel(1))[i], i < 100 ? static_cast<float>(i + 1) : 0.0F) << i;
  }
  EXPECT_EQ(converter.drainOutput(output, BLOCK, 1.0F), 0U);
}

TEST_F(PlaybackRateConverterTest, WsolaCountsItsWarmUpAsReadAheadNotPlayed) {
  constexpr float RATE = 1.5F;
  constexpr size_t PLAYED = BLOCK * 3 / 2;
  EXPECT_TRUE(converter.updateMode(RATE, true));

  const size_t firstBlock = converter.getRequiredInputFrames(BLOCK, RATE);
  EXPECT_GT(firstBlock, PLAYED);
  EXPECT_EQ(process(firstBlock, RATE), PLAYED);

  EXPECT_EQ(converter.getRequiredInputFrames(BLOCK, RATE), PLAYED) << "warmed up already";
}

TEST_F(PlaybackRateConverterTest, WsolaPlayedFramesFollowTheRateAcrossBlocks) {
  constexpr int BLOCKS = 10000;
  for (const float rate : {0.001F, 0.7F, 1.000001F, 1.1F, 3.999F}) {
    SCOPED_TRACE(rate);
    converter.updateMode(rate, true);
    converter.reset();

    size_t played = 0;
    for (int block = 0; block < BLOCKS; ++block) {
      played += process(converter.getRequiredInputFrames(BLOCK, rate), rate);
    }

    EXPECT_NEAR(static_cast<double>(played), static_cast<double>(rate) * BLOCK * BLOCKS, 1.0);
  }
}

TEST_F(PlaybackRateConverterTest, ModeChangeIsReportedOnceAndDropsHeldAudio) {
  EXPECT_TRUE(converter.updateMode(1.0F, false));
  EXPECT_FALSE(converter.updateMode(2.0F, false)) << "same mode at another rate";
  process(converter.getRequiredInputFrames(BLOCK, 1.0F), 1.0F);

  EXPECT_TRUE(converter.updateMode(1.0F, true));
  EXPECT_TRUE(converter.updateMode(1.0F, false));
  EXPECT_EQ(converter.drainOutput(output, BLOCK, 1.0F), 0U);
}

TEST_F(PlaybackRateConverterTest, InputBufferHoldsTheMostAnyModeRequires) {
  const size_t capacity = converter.getInputBuffer().getSize();
  for (const bool preservesPitch : {true, false}) {
    SCOPED_TRACE(preservesPitch);
    converter.updateMode(PlaybackRateConverter::MAX_PLAYBACK_RATE, preservesPitch);
    for (int block = 0; block < 4; ++block) {
      const size_t required =
          converter.getRequiredInputFrames(BLOCK, PlaybackRateConverter::MAX_PLAYBACK_RATE);
      ASSERT_LE(required, capacity);
      process(required, PlaybackRateConverter::MAX_PLAYBACK_RATE);
    }
  }
}

} // namespace

// NOLINTEND

} // namespace audioapi::dsp
