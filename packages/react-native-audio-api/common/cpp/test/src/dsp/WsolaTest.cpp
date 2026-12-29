#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/dsp/Wsola.h>
#include <audioapi/utils/AudioThreadAllocationGuard.h>
#include <audioapi/utils/Constants.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace audioapi::dsp {

// NOLINTBEGIN

namespace {

constexpr float kSampleRate = 44100.0f;
constexpr size_t kQuantum = RENDER_QUANTUM_SIZE;

} // namespace

/// Drives the stretcher like a source that has all of its audio: it reads ahead, and once the input
/// has run out it says how much is left to render.
class WsolaTest : public ::testing::Test {
 protected:
  using Channels = std::vector<std::vector<float>>;

  static constexpr float FREQUENCY = 440.0f;

  static float maxSineStep(float frequency) {
    return 2.0f * PI * frequency / kSampleRate;
  }

  static std::vector<float> cosine(size_t frames, float frequency = FREQUENCY) {
    std::vector<float> samples(frames);
    for (size_t i = 0; i < frames; ++i) {
      samples[i] = static_cast<float>(
          std::cos(2.0 * M_PI * frequency * static_cast<double>(i) / kSampleRate));
    }
    return samples;
  }

  /// Never repeats, so a sample from the wrong place does not match.
  static std::vector<float> chirp(size_t frames, float start = 900.0f) {
    std::vector<float> samples(frames);
    for (size_t i = 0; i < frames; ++i) {
      const double time = static_cast<double>(i) / kSampleRate;
      samples[i] = 0.5f + 0.4f * static_cast<float>(std::sin(time * (start + 2000.0 * time)));
    }
    return samples;
  }

  /// Renders `input` to its end, at `rateAt(output frame)`.
  Channels render(
      const Channels &input,
      const std::function<float(size_t)> &rateAt,
      float pitchFactor = 1.0f) {
    const size_t inputFrames = input[0].size();
    DSPAudioBuffer block(kQuantum, input.size(), kSampleRate);
    DSPAudioBuffer output(kQuantum, input.size(), kSampleRate);
    Channels rendered(input.size());
    size_t framesRead = 0;
    double framesHeld = 0.0;

    const auto readBlock = [&] {
      const size_t frames = std::min(kQuantum, inputFrames - framesRead);
      for (size_t ch = 0; ch < input.size(); ++ch) {
        std::copy_n(input[ch].data() + framesRead, frames, block.getChannel(ch)->begin());
      }
      framesRead += frames;
      framesHeld += static_cast<double>(frames);
      return frames;
    };

    for (size_t renderedFrames = 0;; renderedFrames += kQuantum) {
      const float rate = rateAt(renderedFrames);
      const double framesNeeded = static_cast<double>(rate) * kQuantum +
          static_cast<double>(stretcher_.getLookAheadFrames(rate, pitchFactor));
      std::optional<size_t> framesUntilEnd;
      {
        AudioThreadAllocationGuard::Scope guard;
        size_t frames = 0;
        while (!stretcher_.append(block, frames, kQuantum, pitchFactor) ||
               framesHeld < framesNeeded) {
          frames = readBlock();
          if (frames < kQuantum) {
            stretcher_.append(block, frames, 0, pitchFactor);
            framesUntilEnd = static_cast<size_t>(std::ceil(framesHeld / rate - 1e-6));
            break;
          }
        }
        stretcher_.render(output, 0, kQuantum, rate, pitchFactor, framesUntilEnd);
        EXPECT_EQ(guard.allocationViolations(), 0u) << "at output frame " << renderedFrames;
      }
      framesHeld = std::max(0.0, framesHeld - static_cast<double>(rate) * kQuantum);

      const size_t framesHeard = std::min(kQuantum, framesUntilEnd.value_or(kQuantum));
      for (size_t ch = 0; ch < input.size(); ++ch) {
        const auto samples = output.getChannel(ch)->span();
        rendered[ch].insert(rendered[ch].end(), samples.begin(), samples.begin() + framesHeard);
        for (size_t i = framesHeard; i < kQuantum; ++i) {
          EXPECT_EQ(samples[i], 0.0f) << "sound after the end";
        }
      }
      if (framesUntilEnd && *framesUntilEnd <= kQuantum) {
        return rendered;
      }
    }
  }

  std::vector<float> renderMono(
      const std::vector<float> &input,
      const std::function<float(size_t)> &rateAt,
      float pitchFactor = 1.0f) {
    stretcher_.configure(1, kSampleRate);
    return render({input}, rateAt, pitchFactor)[0];
  }

  std::vector<float>
  renderMono(const std::vector<float> &input, float rate, float pitchFactor = 1.0f) {
    return renderMono(input, [rate](size_t) { return rate; }, pitchFactor);
  }

  static float largestStep(std::span<const float> samples) {
    float largest = 0.0f;
    for (size_t i = 1; i < samples.size(); ++i) {
      largest = std::max(largest, std::abs(samples[i] - samples[i - 1]));
    }
    return largest;
  }

  /// Counted from zero crossings.
  static float frequencyOf(const std::vector<float> &samples) {
    size_t crossings = 0;
    for (size_t i = 1; i < samples.size(); ++i) {
      crossings += (samples[i - 1] < 0.0f) != (samples[i] < 0.0f) ? 1 : 0;
    }
    return static_cast<float>(crossings) / 2.0f * kSampleRate / static_cast<float>(samples.size());
  }

  static size_t framesAt(size_t inputFrames, float rate) {
    return static_cast<size_t>(std::ceil(static_cast<double>(inputFrames) / rate - 1e-6));
  }

  Wsola stretcher_;
};

TEST_F(WsolaTest, IsAnExactCopyAtRateOne) {
  for (const size_t frames : {1, 100, 128, 1000, 30000}) {
    // Another signal per channel, so that a mix-up shows.
    const Channels input{chirp(frames), chirp(frames, 1500.0f)};
    stretcher_.configure(2, kSampleRate);
    EXPECT_EQ(render(input, [](size_t) { return 1.0f; }), input) << frames << " frames";
  }
}

TEST_F(WsolaTest, StartsOnTheFirstFrameAndEndsOnTheLastOneOnTime) {
  for (const float rate : {0.25f, 0.6f, 0.9f, 1.3f, 2.0f, 4.0f}) {
    for (const size_t frames : {500, 2205, 9000, 40000}) {
      const auto input = chirp(frames);
      const auto output = renderMono(input, rate);
      ASSERT_EQ(output.size(), framesAt(frames, rate)) << frames << " frames at " << rate;
      EXPECT_NEAR(output.front(), input.front(), 1e-4f) << frames << " frames at " << rate;
      EXPECT_NEAR(output.back(), input.back(), 1e-4f) << frames << " frames at " << rate;
    }
  }
}

TEST_F(WsolaTest, RateChangesTheLengthAndNotThePitch) {
  const auto input = cosine(static_cast<size_t>(kSampleRate));
  for (const float rate : {0.5f, 0.75f, 1.5f, 2.0f, 3.0f}) {
    const auto output = renderMono(input, rate);
    EXPECT_NEAR(frequencyOf(output), FREQUENCY, FREQUENCY * 0.01f) << "at rate " << rate;
    EXPECT_LE(largestStep(output), maxSineStep(FREQUENCY) * 1.05f) << "at rate " << rate;
  }
}

TEST_F(WsolaTest, PitchFactorChangesThePitchAndNotTheLength) {
  const auto input = cosine(static_cast<size_t>(kSampleRate));
  for (const float pitchFactor : {0.5f, 0.8f, 1.5f, 2.0f}) {
    for (const float rate : {0.75f, 1.0f, 1.5f}) {
      const auto output = renderMono(input, rate, pitchFactor);
      const float expected = FREQUENCY * pitchFactor;
      EXPECT_EQ(output.size(), framesAt(input.size(), rate));
      EXPECT_NEAR(frequencyOf(output), expected, expected * 0.01f)
          << "pitch factor " << pitchFactor << " at rate " << rate;
      // The input is read in steps of the pitch factor, so the last one can fall short of its end.
      EXPECT_NEAR(output.back(), input.back(), maxSineStep(expected))
          << "pitch factor " << pitchFactor << " at rate " << rate;
    }
  }
}

/// At slow rates the playhead gets close to the end long before the output does. Searching past the
/// last frame used to find nothing there, which left a hole of tens of milliseconds.
TEST_F(WsolaTest, KeepsTheLevelUpToTheEnd) {
  constexpr size_t windowFrames = 882; // whole periods of every frequency below
  for (const float rate : {0.3f, 0.375f, 0.5f, 0.75f, 1.5f, 3.0f}) {
    for (const float frequency : {150.0f, 350.0f, 700.0f, 900.0f}) {
      for (const size_t frames : {4800, 4847, 4933, 14400, 14471}) {
        const auto output = renderMono(cosine(frames, frequency), rate);
        float lowestPower = 1.0f;
        for (size_t from = 0; from + windowFrames <= output.size(); from += 64) {
          float power = 0.0f;
          for (size_t i = from; i < from + windowFrames; ++i) {
            power += output[i] * output[i];
          }
          lowestPower = std::min(lowestPower, power / windowFrames);
        }
        EXPECT_GT(std::sqrt(2.0f * lowestPower), 0.6f)
            << frequency << " Hz, " << frames << " frames at " << rate;
      }
    }
  }
}

/// A slow rate leaves output waiting that was made before the end came closer.
TEST_F(WsolaTest, SpeedingUpJustBeforeTheEndStillEndsOnTheLastFrame) {
  constexpr float slow = 0.52f;
  // Different lengths leave different amounts of output waiting.
  for (const size_t frames : {6000, 6101, 6233}) {
    const auto input = cosine(frames);
    const size_t slowQuanta = framesAt(frames, slow) / kQuantum;
    for (const float fast : {1.0f, 4.0f}) {
      for (size_t quantaBeforeEnd = 1; quantaBeforeEnd <= 32; ++quantaBeforeEnd) {
        SCOPED_TRACE(
            ::testing::Message() << frames << " frames, from " << slow << " to " << fast << ", "
                                 << quantaBeforeEnd << " quanta before the end");
        const size_t changeAt = (slowQuanta - quantaBeforeEnd) * kQuantum;
        const auto output =
            renderMono(input, [&](size_t frame) { return frame < changeAt ? slow : fast; });

        const double framesLeft =
            static_cast<double>(frames) - static_cast<double>(changeAt) * slow;
        const auto framesAfter = static_cast<size_t>(std::ceil(framesLeft / fast - 1e-6));
        ASSERT_EQ(output.size(), changeAt + framesAfter);
        EXPECT_NEAR(output.back(), input.back(), 1e-4f);
        // With less than half a hop left there is no room for a smooth way there.
        if (framesAfter > 220) {
          EXPECT_LE(largestStep(output), maxSineStep(FREQUENCY) * 1.5f);
        }
      }
    }
  }
}

TEST_F(WsolaTest, ShortInputHasNoJumps) {
  constexpr float frequency = 200.0f;
  for (const float rate : {0.3f, 0.5f, 0.75f, 1.0f, 1.25f, 2.0f}) {
    for (const size_t frames : {1, 2, 3, 20, 129, 441, 883, 2205}) {
      const auto input = cosine(frames, frequency);
      const auto output = renderMono(input, rate);
      ASSERT_EQ(output.size(), framesAt(frames, rate)) << frames << " frames at " << rate;
      // Input shorter than a period leaves nothing to skip but the way from one level to another.
      EXPECT_LE(largestStep(output), maxSineStep(frequency) * 1.5f * std::max(rate, 1.0f))
          << frames << " frames at " << rate;
    }
  }
}

TEST_F(WsolaTest, ResetStartsOverFromTheNextInput) {
  const auto input = chirp(9000);
  const auto expected = renderMono(input, 1.5f);

  stretcher_.configure(1, kSampleRate);
  render({cosine(5000)}, [](size_t) { return 0.7f; });
  stretcher_.reset();
  EXPECT_EQ(stretcher_.getBufferedInputFrames(), 0u);

  EXPECT_EQ(render({input}, [](size_t) { return 1.5f; })[0], expected);
}

TEST_F(WsolaTest, AppendAsksForInputUntilItCanRender) {
  stretcher_.configure(1, kSampleRate);
  DSPAudioBuffer silence(kQuantum, 1, kSampleRate);
  silence.zero();
  size_t blocks = 0;
  while (!stretcher_.append(silence, kQuantum, kQuantum, 1.0f)) {
    ASSERT_LT(++blocks, 1000u);
  }
  EXPECT_GT(blocks, 0u);

  // An octave factor this high would need seconds of input; the queue holds half a second.
  stretcher_.configure(1, kSampleRate);
  const auto halfASecond = static_cast<size_t>(kSampleRate / 2.0f);
  while (!stretcher_.append(silence, kQuantum, kQuantum, 64.0f)) {
    ASSERT_LT(stretcher_.getBufferedInputFrames(), halfASecond);
  }
  EXPECT_GE(stretcher_.getBufferedInputFrames(), halfASecond);
}

TEST_F(WsolaTest, LookAheadGrowsWithRateAndPitchUpToALimit) {
  stretcher_.configure(1, kSampleRate);
  EXPECT_LT(stretcher_.getLookAheadFrames(0.5f, 1.0f), stretcher_.getLookAheadFrames(1.0f, 1.0f));
  EXPECT_LT(stretcher_.getLookAheadFrames(1.0f, 1.0f), stretcher_.getLookAheadFrames(1.0f, 1.5f));
  const auto limit = static_cast<size_t>(kSampleRate / 4.0f);
  EXPECT_EQ(stretcher_.getLookAheadFrames(4.0f, 16.0f), limit);
}

TEST_F(WsolaTest, RendersSilenceWithoutAnythingToDo) {
  DSPAudioBuffer output(kQuantum, 1, kSampleRate);
  const auto expectSilenceAt = [&](float rate) {
    std::ranges::fill(output.getChannel(0)->span(), 1.0f);
    stretcher_.render(output, 0, kQuantum, rate, 1.0f, std::nullopt);
    for (const float sample : output.getChannel(0)->span()) {
      ASSERT_EQ(sample, 0.0f);
    }
  };

  // Not configured yet.
  expectSilenceAt(1.0f);
  stretcher_.configure(1, kSampleRate);
  // No input.
  expectSilenceAt(1.0f);
  // Held.
  expectSilenceAt(0.0f);
}

// NOLINTEND

} // namespace audioapi::dsp
