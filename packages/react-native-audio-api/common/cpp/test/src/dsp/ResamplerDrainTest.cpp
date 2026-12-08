#include <audioapi/dsp/r8brain/Resampler.hpp>
#include <audioapi/utils/AudioBuffer.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <tuple>

using namespace audioapi;

// NOLINTBEGIN

namespace {

constexpr int CHUNK_FRAMES = 4096;

class ResamplerDrainTest : public ::testing::TestWithParam<std::tuple<double, double>> {};

} // namespace

// The encoders drain for getDrainSteps() steps and expect every input frame back. A fixed bound
// of 64 steps dropped up to 200 ms at high downsampling ratios (96 -> 8 kHz, 192 -> 8 kHz).
TEST_P(ResamplerDrainTest, DrainStepsFlushEveryHeldBackFrame) {
  const auto [inputRate, outputRate] = GetParam();
  const int inputFrames = 50000;

  r8b::MultiChannelResampler resampler(inputRate, outputRate, 1, CHUNK_FRAMES);
  AudioBuffer input(CHUNK_FRAMES, 1, static_cast<float>(inputRate));
  AudioBuffer output(
      static_cast<size_t>(resampler.getMaxOutLen()), 1, static_cast<float>(outputRate));
  AudioBuffer silence(r8b::DRAIN_STEP_FRAMES, 1, static_cast<float>(inputRate));

  int64_t produced = 0;
  for (int offset = 0; offset < inputFrames; offset += CHUNK_FRAMES) {
    produced += resampler.process(input, std::min(CHUNK_FRAMES, inputFrames - offset), output);
  }
  for (int step = 0; step < resampler.getDrainSteps(); ++step) {
    produced += resampler.process(silence, r8b::DRAIN_STEP_FRAMES, output);
  }

  EXPECT_GE(produced, std::llround(inputFrames * outputRate / inputRate));
}

INSTANTIATE_TEST_SUITE_P(
    RatePairs,
    ResamplerDrainTest,
    ::testing::Values(
        std::make_tuple(44100.0, 48000.0),
        std::make_tuple(48000.0, 44100.0),
        std::make_tuple(8000.0, 48000.0),
        std::make_tuple(96000.0, 8000.0),
        std::make_tuple(192000.0, 8000.0),
        std::make_tuple(768000.0, 48000.0),
        std::make_tuple(768000.0, 3000.0)));

// NOLINTEND
