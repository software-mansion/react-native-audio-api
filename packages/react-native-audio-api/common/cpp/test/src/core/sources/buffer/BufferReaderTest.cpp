#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/buffer/BufferReader.h>
#include <audioapi/utils/Constants.h>
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <random>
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

std::shared_ptr<AudioBuffer> makeBuffer(size_t frames) {
  auto buffer = std::make_shared<AudioBuffer>(frames, 2, SAMPLE_RATE);
  for (size_t ch = 0; ch < 2; ++ch) {
    auto span = buffer->getChannel(ch)->span();
    for (size_t i = 0; i < frames; ++i) {
      span[i] = sampleAt(i, ch);
    }
  }
  return buffer;
}

} // namespace

/// Params: playback rate, loop, buffer length. The rate is a float, as in the engine: a double -0.9
/// can land exactly on the first frame, where rounding decides whether that frame plays.
class BufferReaderRateTest : public ::testing::TestWithParam<std::tuple<float, bool, size_t>> {};

TEST_P(BufferReaderRateTest, MatchesFrameByFrameInterpolation) {
  const auto [rate, loop, length] = GetParam();
  const size_t start = loop ? length / 5 : 0;
  const size_t end = loop ? length - length / 5 : length;
  auto buffer = makeBuffer(length);

  BufferReader reader(SAMPLE_RATE);
  (void)reader.exchangeBuffer(buffer);
  reader.setLoopStart(static_cast<double>(start) / SAMPLE_RATE);
  reader.setLoopEnd(static_cast<double>(end) / SAMPLE_RATE);
  reader.setLoop(loop);
  const double first = static_cast<double>(rate > 0.0 ? start : end - 1);
  reader.setPosition(first);

  DSPAudioBuffer output(QUANTUM, 2, SAMPLE_RATE);
  double position = first;
  bool ended = false;
  for (size_t q = 0; q < QUANTA; ++q) {
    reader.render(output, 0, QUANTUM, rate);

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
    BufferReaderRateTest,
    ::testing::Combine(
        ::testing::Values(0.013, 0.5, 0.9, 1.7, 7.3, -0.013, -0.5, -0.9, -1.0, -1.7, -7.3),
        ::testing::Bool(),
        ::testing::Values(size_t{15}, size_t{128}, size_t{1000})));

/// Param: playback rate.
class BufferReaderBudgetTest : public ::testing::TestWithParam<double> {};

TEST_P(BufferReaderBudgetTest, PlaysExactlyTheFrameBudgetAcrossLoops) {
  constexpr size_t length = 150;
  constexpr double budget = 1000.3;
  const double rate = GetParam();
  BufferReader limited(SAMPLE_RATE);
  BufferReader endless(SAMPLE_RATE);
  for (auto *reader : {&limited, &endless}) {
    (void)reader->exchangeBuffer(makeBuffer(length));
    reader->setLoop(true);
    reader->setPosition(rate > 0.0 ? 0.0 : static_cast<double>(length - 1));
  }
  limited.setFrameBudget(budget);

  const auto framesToPlay = static_cast<size_t>(std::ceil(budget / std::fabs(rate)));
  DSPAudioBuffer output(QUANTUM, 2, SAMPLE_RATE);
  DSPAudioBuffer expected(QUANTUM, 2, SAMPLE_RATE);
  for (size_t frame = 0; frame < framesToPlay + 2 * QUANTUM; frame += QUANTUM) {
    limited.render(output, 0, QUANTUM, rate);
    endless.render(expected, 0, QUANTUM, rate);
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
  BufferReader reader(SAMPLE_RATE);
  (void)reader.exchangeBuffer(ones);
  reader.setLoop(true);
  reader.setPosition(rate > 0.0 ? 0.0 : static_cast<double>(length - 1));
  reader.setFrameBudget(budget);

  DSPAudioBuffer output(QUANTUM, 1, SAMPLE_RATE);
  size_t playedFrames = 0;
  for (size_t frame = 0; frame < framesToRender; frame += QUANTUM) {
    reader.render(output, 0, QUANTUM, rate);
    playedFrames += std::ranges::count_if(
        output.getChannel(0)->span(), [](float sample) { return sample != 0.0f; });
  }
  return playedFrames;
}

/// Counting such a budget down leaves a rounding error, which must not play one more frame.
TEST_P(BufferReaderBudgetTest, BudgetOfWholeStepsPlaysNoExtraFrame) {
  const double rate = GetParam();
  for (size_t framesToPlay = 1; framesToPlay < 4 * QUANTUM; ++framesToPlay) {
    const double budget = static_cast<double>(framesToPlay) * std::fabs(rate);
    ASSERT_EQ(countPlayedFrames(budget, rate, framesToPlay + QUANTUM), framesToPlay);
  }
}

/// The rounding error grows with the budget. This rate and length leave more than 1e-6 frames.
TEST(BufferReaderTest, LongBudgetOfWholeStepsPlaysNoExtraFrame) {
  constexpr size_t framesToPlay = 322453;
  constexpr double rate = static_cast<double>(7.3f) * static_cast<double>(48000.0f / 44100.0f);
  EXPECT_EQ(countPlayedFrames(framesToPlay * rate, rate, framesToPlay + 2 * QUANTUM), framesToPlay);
}

TEST(BufferReaderTest, TinyBudgetIsPlayedInFull) {
  constexpr double budget = 1.5e-6;
  constexpr double rate = 1e-8f;
  EXPECT_EQ(
      countPlayedFrames(budget, rate, 4 * QUANTUM), static_cast<size_t>(std::ceil(budget / rate)));
}

INSTANTIATE_TEST_SUITE_P(
    Rates,
    BufferReaderBudgetTest,
    ::testing::Values(0.013, 0.9, 1.7, 7.3, -0.013, -0.9, -1.7, -7.3));

TEST(BufferReaderTest, ReverseReadsEveryOtherFrameDownToTheStart) {
  constexpr size_t length = 200;
  BufferReader reader(SAMPLE_RATE);
  (void)reader.exchangeBuffer(makeBuffer(length));
  reader.setPosition(static_cast<double>(length - 1));

  DSPAudioBuffer output(QUANTUM, 2, SAMPLE_RATE);
  reader.render(output, 0, QUANTUM, -2.0);

  auto channel = output.getChannel(0)->span();
  for (size_t i = 0; i < QUANTUM; ++i) {
    const float expected = 2 * i < length ? sampleAt(length - 1 - 2 * i, 0) : 0.0f;
    ASSERT_NEAR(channel[i], expected, 1e-5f) << "frame " << i;
  }
}

/// `frame / sampleRate * sampleRate` can land just below `frame`. That noise must not count as a
/// fractional position, or the reader would interpolate instead of copying blocks.
TEST(BufferReaderTest, SeekToAWholeFrameHasNoFractionalPosition) {
  constexpr float sampleRate = 24000.0f;
  constexpr size_t length = 8 * QUANTUM;
  BufferReader reader(sampleRate);
  (void)reader.exchangeBuffer(std::make_shared<AudioBuffer>(length, 1, sampleRate));
  for (size_t frame = 0; frame < length; ++frame) {
    reader.seek(static_cast<double>(frame) / sampleRate);
    ASSERT_EQ(reader.getPosition(), static_cast<double>(frame));
  }
}

/// Backwards, playback ends in front of the range, where the wrap before it must not count as unheard.
TEST(BufferReaderTest, LoopsBeforeTheEndAreHeardInBothDirections) {
  constexpr size_t length = 40;
  for (const double rate : {1.0, -1.0}) {
    BufferReader reader(SAMPLE_RATE);
    (void)reader.exchangeBuffer(makeBuffer(length));
    reader.setLoop(true);
    reader.setPosition(rate > 0.0 ? 0.0 : static_cast<double>(length - 1));
    reader.setFrameBudget(3 * length);

    DSPAudioBuffer output(QUANTUM, 2, SAMPLE_RATE);
    EXPECT_EQ(reader.render(output, 0, QUANTUM, rate), 3 * length);
    EXPECT_EQ(reader.takeHeardLoops(0.0), 2) << "rate " << rate;
  }
}

/// What was read ahead can span a change of the loop. Loops in there count as heard right away, and
/// only until they really are, the position can be off.
TEST(BufferReaderTest, KnowsWhatIsHeardAcrossLoopChanges) {
  constexpr size_t length = 4000;
  auto buffer = std::make_shared<AudioBuffer>(length, 1, SAMPLE_RATE);
  for (size_t i = 0; i < length; ++i) {
    buffer->getChannel(0)->span()[i] = static_cast<float>(i);
  }
  std::mt19937 random(7);
  const auto pick = [&random](size_t from, size_t to) {
    return std::uniform_int_distribution<size_t>(from, to)(random);
  };
  DSPAudioBuffer output(QUANTUM, 1, SAMPLE_RATE);

  for (size_t run = 0; run < 200; ++run) {
    BufferReader reader(SAMPLE_RATE);
    (void)reader.exchangeBuffer(buffer);
    reader.setLoop(true);
    reader.setLoopStart(100 / SAMPLE_RATE);
    reader.setLoopEnd(static_cast<double>(pick(150, 900)) / SAMPLE_RATE);
    reader.setPosition(100);

    // The frame that each output frame came from.
    std::vector<size_t> path;
    size_t heard = 0;
    int heardLoops = 0;
    size_t settledUntil = 0;
    for (size_t change = 0; change < 6; ++change) {
      for (size_t quantum = pick(10, 20); quantum > 0; --quantum) {
        reader.read(output, QUANTUM);
        for (float sample : output.getChannel(0)->span()) {
          path.push_back(static_cast<size_t>(sample));
        }
        heard = std::max(heard, path.size() - std::min<size_t>(path.size(), pick(600, 900)));
        const auto unheard = static_cast<double>(path.size() - heard);
        if (heard >= settledUntil) {
          ASSERT_EQ(std::lround(reader.getHeardTime(unheard) * SAMPLE_RATE), path[heard])
              << "run " << run << " change " << change;
        }
        heardLoops += reader.takeHeardLoops(unheard);
        int loops = 0;
        for (size_t i = 1; i <= std::max(heard, settledUntil); ++i) {
          loops += path[i] < path[i - 1] ? 1 : 0;
        }
        ASSERT_EQ(heardLoops, loops) << "run " << run << " change " << change;
      }
      // As much as a stretcher keeps, because it has made output from it already.
      const size_t givenBack = path.size() - heard - pick(1, 480);
      reader.rewind(static_cast<double>(givenBack));
      path.resize(path.size() - givenBack);
      // Around the position, so that reading simply goes on.
      const auto position = static_cast<size_t>(reader.getPosition());
      size_t previous = path[heard];
      for (size_t i = heard + 1; i <= path.size(); ++i) {
        const size_t next = i < path.size() ? path[i] : position;
        if (next < previous) {
          settledUntil = path.size();
        }
        previous = next;
      }
      const size_t loopStart = pick(0, position);
      reader.setLoopStart(static_cast<double>(loopStart) / SAMPLE_RATE);
      reader.setLoopEnd(static_cast<double>(pick(position + 30, 3950)) / SAMPLE_RATE);
    }
  }
}

// Rounding in the summed cursor must not carry the neighbour read past the buffer (seen by ASan).
TEST(BufferReaderTest, TinyRateNearTheEndStaysInsideTheBuffer) {
  constexpr size_t length = 1000;
  const double last = static_cast<double>(length - 1);
  const double ulp = last - std::nextafter(last, 0.0);
  // Each step rounds up to a whole ulp, so the cursor runs ahead of `frames * rate`.
  const double rate = 0.6 * ulp;
  BufferReader reader(SAMPLE_RATE);
  (void)reader.exchangeBuffer(makeBuffer(length));
  reader.setPosition(last - 100 * ulp);

  DSPAudioBuffer output(QUANTUM, 2, SAMPLE_RATE);
  reader.render(output, 0, QUANTUM, rate);

  for (float sample : output.getChannel(0)->span()) {
    ASSERT_NEAR(sample, sampleAt(length - 1, 0), 1e-5f);
  }
}

// The difference of two neighbours overflows here, though both of them and every value between fit.
TEST(BufferReaderTest, LargeSamplesOfOppositeSignsDoNotOverflow) {
  constexpr size_t length = 1000;
  constexpr float peak = 2e38f;
  auto buffer = std::make_shared<AudioBuffer>(length, 1, SAMPLE_RATE);
  auto source = buffer->getChannel(0)->span();
  for (size_t i = 0; i < length; ++i) {
    source[i] = i % 2 == 0 ? peak : -peak;
  }
  BufferReader reader(SAMPLE_RATE);
  (void)reader.exchangeBuffer(buffer);

  DSPAudioBuffer output(QUANTUM, 1, SAMPLE_RATE);
  reader.render(output, 0, QUANTUM, 0.5);

  auto channel = output.getChannel(0)->span();
  for (size_t i = 0; i < QUANTUM; ++i) {
    ASSERT_EQ(channel[i], i % 2 == 0 ? source[i / 2] : 0.0f) << "frame " << i;
  }
}

// NOLINTEND
