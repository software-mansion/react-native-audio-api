#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/buffer/QueueBufferProcessor.h>
#include <audioapi/core/sources/buffer/SingleBufferProcessor.h>
#include <audioapi/utils/Constants.h>
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <tuple>
#include <vector>

using namespace audioapi;

// NOLINTBEGIN

namespace {

constexpr float SAMPLE_RATE = 48000.0f;
constexpr size_t QUANTUM = RENDER_QUANTUM_SIZE;
constexpr size_t QUANTA = 40;

/// Curved, so a wrong index or factor cannot land on the right value, and distinct per channel.
float sampleAt(size_t frame, size_t channel) {
  return std::sin(0.37f * static_cast<float>(frame) + static_cast<float>(channel));
}

std::shared_ptr<AudioBuffer> makeBuffer(size_t frames, size_t firstFrame = 0) {
  auto buffer = std::make_shared<AudioBuffer>(frames, 2, SAMPLE_RATE);
  for (size_t ch = 0; ch < 2; ++ch) {
    auto span = buffer->getChannel(ch)->span();
    for (size_t i = 0; i < frames; ++i) {
      span[i] = sampleAt(firstFrame + i, ch);
    }
  }
  return buffer;
}

} // namespace

/// Params: playback rate, loop, buffer length. The rate is a float, as in the engine: a double -0.9
/// can land exactly on the first frame, where rounding decides whether that frame plays.
class SingleBufferProcessorRateTest
    : public ::testing::TestWithParam<std::tuple<float, bool, size_t>> {};

TEST_P(SingleBufferProcessorRateTest, MatchesFrameByFrameInterpolation) {
  const auto [rate, loop, length] = GetParam();
  const size_t start = loop ? length / 5 : 0;
  const size_t end = loop ? length - length / 5 : length;
  auto buffer = makeBuffer(length);

  SingleBufferProcessor processor;
  processor.setBuffer(buffer);
  processor.setStartFrame(start);
  processor.setEndFrame(end);
  processor.setLoop(loop);
  const double first = static_cast<double>(rate > 0.0 ? start : end - 1);
  processor.setPosition(first);

  DSPAudioBuffer output(QUANTUM, 2, SAMPLE_RATE);
  double position = first;
  bool ended = false;
  for (size_t q = 0; q < QUANTA; ++q) {
    processor.process(output, 0, QUANTUM, rate, true, SAMPLE_RATE);

    for (size_t i = 0; i < QUANTUM; ++i) {
      const double range = static_cast<double>(end - start);
      while (loop && position >= static_cast<double>(end)) {
        position -= range;
      }
      while (loop && position < static_cast<double>(start)) {
        position += range;
      }
      ended =
          ended || position >= static_cast<double>(end) || position < static_cast<double>(start);

      const auto index = static_cast<size_t>(ended ? 0.0 : position);
      const auto factor = static_cast<float>(position - static_cast<double>(index));
      for (size_t ch = 0; ch < 2; ++ch) {
        float expected = 0.0f;
        if (!ended) {
          const float current = sampleAt(index, ch);
          if (index + 1 < end) {
            expected = current + factor * (sampleAt(index + 1, ch) - current);
          } else if (loop) {
            expected = current + factor * (sampleAt(start, ch) - current);
          } else {
            // The last frame of a one-shot buffer extrapolates from its predecessor.
            expected = current + factor * (current - sampleAt(index - 1, ch));
          }
        }
        ASSERT_NEAR(output.getChannel(ch)->span()[i], expected, 1e-5f)
            << "channel " << ch << " quantum " << q << " frame " << i;
      }
      position += rate;
    }
  }
}

INSTANTIATE_TEST_SUITE_P(
    RatesLoopsLengths,
    SingleBufferProcessorRateTest,
    ::testing::Combine(
        ::testing::Values(0.013, 0.5, 0.9, 1.7, 7.3, -0.013, -0.5, -0.9, -1.0, -1.7, -7.3),
        ::testing::Bool(),
        ::testing::Values(size_t{15}, size_t{128}, size_t{1000})));

/// Param: playback rate.
class SingleBufferProcessorBudgetTest : public ::testing::TestWithParam<double> {};

TEST_P(SingleBufferProcessorBudgetTest, PlaysExactlyTheFrameBudgetAcrossLoops) {
  constexpr size_t length = 150;
  constexpr double budget = 1000.3;
  const double rate = GetParam();
  SingleBufferProcessor limited;
  SingleBufferProcessor endless;
  for (auto *processor : {&limited, &endless}) {
    processor->setBuffer(makeBuffer(length));
    processor->setEndFrame(length);
    processor->setLoop(true);
    processor->setPosition(rate > 0.0 ? 0.0 : static_cast<double>(length - 1));
  }
  limited.setFrameBudget(budget);

  const auto framesToPlay = static_cast<size_t>(std::ceil(budget / std::fabs(rate)));
  DSPAudioBuffer output(QUANTUM, 2, SAMPLE_RATE);
  DSPAudioBuffer expected(QUANTUM, 2, SAMPLE_RATE);
  for (size_t frame = 0; frame < framesToPlay + 2 * QUANTUM; frame += QUANTUM) {
    limited.process(output, 0, QUANTUM, rate, true, SAMPLE_RATE);
    endless.process(expected, 0, QUANTUM, rate, true, SAMPLE_RATE);
    for (size_t ch = 0; ch < 2; ++ch) {
      for (size_t i = 0; i < QUANTUM; ++i) {
        const float value = frame + i < framesToPlay ? expected.getChannel(ch)->span()[i] : 0.0f;
        ASSERT_NEAR(output.getChannel(ch)->span()[i], value, 1e-5f)
            << "channel " << ch << " frame " << frame + i;
      }
    }
  }
}

/// How many frames a looping buffer plays with `budget`, of the first `framesToRender`.
size_t countPlayedFrames(double budget, double rate, size_t framesToRender) {
  constexpr size_t length = 150;
  auto ones = std::make_shared<AudioBuffer>(length, 1, SAMPLE_RATE);
  std::ranges::fill(ones->getChannel(0)->span(), 1.0f);
  SingleBufferProcessor processor;
  processor.setBuffer(ones);
  processor.setEndFrame(length);
  processor.setLoop(true);
  processor.setPosition(rate > 0.0 ? 0.0 : static_cast<double>(length - 1));
  processor.setFrameBudget(budget);

  DSPAudioBuffer output(QUANTUM, 1, SAMPLE_RATE);
  size_t playedFrames = 0;
  for (size_t frame = 0; frame < framesToRender; frame += QUANTUM) {
    processor.process(output, 0, QUANTUM, rate, true, SAMPLE_RATE);
    playedFrames += std::ranges::count_if(
        output.getChannel(0)->span(), [](float sample) { return sample != 0.0f; });
  }
  return playedFrames;
}

/// Counting such a budget down leaves a rounding error, which must not play one more frame.
TEST_P(SingleBufferProcessorBudgetTest, BudgetOfWholeStepsPlaysNoExtraFrame) {
  const double rate = GetParam();
  for (size_t framesToPlay = 1; framesToPlay < 4 * QUANTUM; ++framesToPlay) {
    const double budget = static_cast<double>(framesToPlay) * std::fabs(rate);
    ASSERT_EQ(countPlayedFrames(budget, rate, framesToPlay + QUANTUM), framesToPlay);
  }
}

/// The rounding error grows with the budget. This rate and length leave more than 1e-6 frames.
TEST(SingleBufferProcessorTest, LongBudgetOfWholeStepsPlaysNoExtraFrame) {
  constexpr size_t framesToPlay = 322453;
  constexpr double rate = static_cast<double>(7.3f) * static_cast<double>(48000.0f / 44100.0f);
  EXPECT_EQ(countPlayedFrames(framesToPlay * rate, rate, framesToPlay + 2 * QUANTUM), framesToPlay);
}

TEST(SingleBufferProcessorTest, TinyBudgetIsPlayedInFull) {
  constexpr double budget = 1.5e-6;
  constexpr double rate = 1e-8f;
  EXPECT_EQ(
      countPlayedFrames(budget, rate, 4 * QUANTUM), static_cast<size_t>(std::ceil(budget / rate)));
}

INSTANTIATE_TEST_SUITE_P(
    Rates,
    SingleBufferProcessorBudgetTest,
    ::testing::Values(0.013, 0.9, 1.7, 7.3, -0.013, -0.9, -1.7, -7.3));

TEST(SingleBufferProcessorTest, ReverseReadsEveryOtherFrameDownToTheStart) {
  constexpr size_t length = 200;
  SingleBufferProcessor processor;
  processor.setBuffer(makeBuffer(length));
  processor.setEndFrame(length);
  processor.setPosition(static_cast<double>(length - 1));

  DSPAudioBuffer output(QUANTUM, 2, SAMPLE_RATE);
  processor.process(output, 0, QUANTUM, -2.0, true, SAMPLE_RATE);

  auto channel = output.getChannel(0)->span();
  for (size_t i = 0; i < QUANTUM; ++i) {
    const float expected = 2 * i < length ? sampleAt(length - 1 - 2 * i, 0) : 0.0f;
    ASSERT_NEAR(channel[i], expected, 1e-5f) << "frame " << i;
  }
}

// Rounding in the summed cursor must not carry the neighbour read past the buffer (seen by ASan).
TEST(SingleBufferProcessorTest, TinyRateNearTheEndStaysInsideTheBuffer) {
  constexpr size_t length = 1000;
  const double last = static_cast<double>(length - 1);
  const double ulp = last - std::nextafter(last, 0.0);
  // Each step rounds up to a whole ulp, so the cursor runs ahead of `frames * rate`.
  const double rate = 0.6 * ulp;
  SingleBufferProcessor processor;
  processor.setBuffer(makeBuffer(length));
  processor.setEndFrame(length);
  processor.setPosition(last - 100 * ulp);

  DSPAudioBuffer output(QUANTUM, 2, SAMPLE_RATE);
  processor.process(output, 0, QUANTUM, rate, true, SAMPLE_RATE);

  for (float sample : output.getChannel(0)->span()) {
    ASSERT_NEAR(sample, sampleAt(length - 1, 0), 1e-5f);
  }
}

// The difference of two neighbours overflows here, though both of them and every value between fit.
TEST(SingleBufferProcessorTest, LargeSamplesOfOppositeSignsDoNotOverflow) {
  constexpr size_t length = 1000;
  constexpr float peak = 2e38f;
  auto buffer = std::make_shared<AudioBuffer>(length, 1, SAMPLE_RATE);
  auto source = buffer->getChannel(0)->span();
  for (size_t i = 0; i < length; ++i) {
    source[i] = i % 2 == 0 ? peak : -peak;
  }
  SingleBufferProcessor processor;
  processor.setBuffer(buffer);
  processor.setEndFrame(length);

  DSPAudioBuffer output(QUANTUM, 1, SAMPLE_RATE);
  processor.process(output, 0, QUANTUM, 0.5, true, SAMPLE_RATE);

  auto channel = output.getChannel(0)->span();
  for (size_t i = 0; i < QUANTUM; ++i) {
    ASSERT_EQ(channel[i], i % 2 == 0 ? source[i / 2] : 0.0f) << "frame " << i;
  }
}

/// Param: playback rate.
class QueueBufferProcessorForwardTest : public ::testing::TestWithParam<double> {};

TEST_P(QueueBufferProcessorForwardTest, InterpolatesSeamlesslyAcrossBuffers) {
  const double rate = GetParam();
  BufferQueue queue;
  size_t total = 0;
  // From shorter than a step to longer than a quantum.
  for (size_t length : {300, 1, 5, 128, 129, 2, 700}) {
    queue.emplace_back(total, makeBuffer(length, total));
    total += length;
  }

  QueueBufferProcessor processor(&queue, {});
  DSPAudioBuffer output(QUANTUM, 2, SAMPLE_RATE);
  double position = 0.0;
  for (size_t q = 0; q < QUANTA; ++q) {
    processor.process(output, 0, QUANTUM, rate, true, SAMPLE_RATE);
    for (size_t i = 0; i < QUANTUM; ++i, position += rate) {
      const auto index = static_cast<size_t>(position);
      if (index + 1 >= total) {
        return;
      }
      const auto factor = static_cast<float>(position - static_cast<double>(index));
      for (size_t ch = 0; ch < 2; ++ch) {
        const float current = sampleAt(index, ch);
        ASSERT_NEAR(
            output.getChannel(ch)->span()[i],
            current + factor * (sampleAt(index + 1, ch) - current),
            1e-5f)
            << "channel " << ch << " quantum " << q << " frame " << i;
      }
    }
  }
}

INSTANTIATE_TEST_SUITE_P(
    Rates,
    QueueBufferProcessorForwardTest,
    ::testing::Values(0.3, 0.9, 1.7, 7.3));

// NOLINTEND
