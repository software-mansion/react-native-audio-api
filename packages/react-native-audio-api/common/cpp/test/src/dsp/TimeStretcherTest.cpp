#include <audioapi/dsp/FrameReader.h>
#include <audioapi/dsp/TimeStretcher.h>
#include <audioapi/utils/AudioThreadAllocationGuard.h>
#include <audioapi/utils/Constants.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

using namespace audioapi;
using namespace audioapi::dsp;
// NOLINTBEGIN

namespace {

constexpr float SAMPLE_RATE = 48000.0f;
constexpr size_t QUANTUM = RENDER_QUANTUM_SIZE;

/// Every frame has a value of its own, so the output tells which ones it is made of.
float valueOf(size_t frame) {
  return static_cast<float>(frame + 1) / 65536.0f;
}

class RisingReader final : public FrameReader {
 public:
  explicit RisingReader(size_t size) : available(size), size_(size) {}

  size_t read(DSPAudioBuffer &output, size_t frames) override {
    const size_t count = std::min(frames, available - position);
    for (size_t i = 0; i < count; ++i) {
      output.getChannel(0)->span()[i] = valueOf(position + i);
    }
    position += count;
    return count;
  }

  [[nodiscard]] bool hasEnded() const override {
    return position == size_;
  }

  size_t position = 0;
  /// Less than the whole size: the rest is not there yet.
  size_t available;

 private:
  size_t size_;
};

} // namespace

class TimeStretcherTest : public ::testing::Test {
 protected:
  TimeStretcherTest() {
    stretcher.configure(1, SAMPLE_RATE);
  }

  size_t render(FrameReader &reader, float rate, size_t offset = 0, float pitchFactor = 1.0f) {
    AudioThreadAllocationGuard::Scope guard;
    const size_t rendered =
        stretcher.render(reader, output, offset, QUANTUM - offset, rate, pitchFactor);
    EXPECT_EQ(guard.allocationViolations(), 0u);
    return rendered;
  }

  bool isAtEnd(const FrameReader &reader) const {
    return reader.hasEnded() && stretcher.heldFrames() == 0.0;
  }

  float outputAt(size_t frame) {
    return output.getChannel(0)->span()[frame];
  }

  TimeStretcher stretcher;
  DSPAudioBuffer output{QUANTUM, 1, SAMPLE_RATE};
};

TEST_F(TimeStretcherTest, CopiesTheSourceAtUnityRateAndEndsWithIt) {
  static constexpr size_t FRAMES = 40 * QUANTUM + 17;
  RisingReader reader(FRAMES);

  size_t frame = 0;
  for (bool hasEnded = false; !hasEnded;) {
    render(reader, 1.0f);
    hasEnded = isAtEnd(reader);
    for (size_t i = 0; i < QUANTUM; ++i, ++frame) {
      ASSERT_EQ(outputAt(i), frame < FRAMES ? valueOf(frame) : 0.0f) << "frame " << frame;
    }
    ASSERT_EQ(hasEnded, frame >= FRAMES);
  }
}

TEST_F(TimeStretcherTest, StartsAtTheOffset) {
  static constexpr size_t OFFSET = 40;
  RisingReader reader(100 * QUANTUM);
  render(reader, 1.0f, OFFSET);

  EXPECT_EQ(outputAt(OFFSET - 1), 0.0f);
  EXPECT_EQ(outputAt(OFFSET), valueOf(0));
  EXPECT_EQ(outputAt(QUANTUM - 1), valueOf(QUANTUM - 1 - OFFSET));

  render(reader, 1.0f);
  EXPECT_EQ(outputAt(0), valueOf(QUANTUM - OFFSET));
}

TEST_F(TimeStretcherTest, HeldFramesTellHowFarTheReaderIsAhead) {
  for (const float rate : {0.5f, 1.0f, 1.5f, 3.0f}) {
    TimeStretcher fresh;
    fresh.configure(1, SAMPLE_RATE);
    RisingReader reader(500 * QUANTUM);
    for (size_t quantum = 1; quantum <= 50; ++quantum) {
      fresh.render(reader, output, 0, QUANTUM, rate, 1.0f);
      const double heard = static_cast<double>(rate) * static_cast<double>(quantum * QUANTUM);
      ASSERT_NEAR(static_cast<double>(reader.position) - fresh.heldFrames(), heard, 1e-3);
    }
  }
}

TEST_F(TimeStretcherTest, WhatIsGivenBackCanBeReplaced) {
  RisingReader reader(100 * QUANTUM);
  for (size_t quantum = 0; quantum < 10; ++quantum) {
    render(reader, 1.0f);
  }

  const size_t givenBack = stretcher.giveBack();
  EXPECT_EQ(reader.position - givenBack, 10 * QUANTUM);
  EXPECT_EQ(stretcher.heldFrames(), 0.0);

  // Something else follows right after the last frame that was heard.
  reader.position = 60 * QUANTUM;
  render(reader, 1.0f);
  EXPECT_EQ(outputAt(0), valueOf(60 * QUANTUM));
}

/// So much input is needed for one block at these pitches that the stretcher can't hold it all.
TEST_F(TimeStretcherTest, StartsAtOnceAtAnExtremePitch) {
  for (const float pitchFactor : {4.0f, 8.0f, 16.0f}) {
    TimeStretcher fresh;
    fresh.configure(1, SAMPLE_RATE);
    RisingReader reader(1000 * QUANTUM);
    for (size_t quantum = 0; quantum < 100; ++quantum) {
      AudioThreadAllocationGuard::Scope guard;
      fresh.render(reader, output, 0, QUANTUM, 1.0f, pitchFactor);
      ASSERT_EQ(guard.allocationViolations(), 0u) << "pitch " << pitchFactor;
      for (size_t i = 0; i < QUANTUM; ++i) {
        ASSERT_GT(outputAt(i), 0.0f) << "pitch " << pitchFactor << " quantum " << quantum;
      }
    }
  }
}

TEST_F(TimeStretcherTest, PitchThatFollowsTheRateIsPlainResampling) {
  for (const float rate : {0.3f, 0.5f, 1.0f, 1.7f, 4.0f}) {
    static constexpr size_t FRAMES = 20000;
    stretcher.configure(1, SAMPLE_RATE);
    stretcher.reset();
    RisingReader reader(FRAMES);
    size_t rendered = 0;
    for (bool hasEnded = false; !hasEnded;) {
      const size_t frames = render(reader, rate, 0, rate);
      for (size_t i = 0; i < frames; ++i, ++rendered) {
        const double frame = std::min(rate * static_cast<double>(rendered), FRAMES - 1.0);
        ASSERT_NEAR(outputAt(i) * 65536.0, frame + 1, 1.01 * rate + 0.02)
            << "frame " << rendered << " at " << rate;
      }
      hasEnded = isAtEnd(reader);
    }
    EXPECT_EQ(rendered, static_cast<size_t>(std::ceil(FRAMES / rate - 1e-3)));
  }
}

TEST_F(TimeStretcherTest, WaitsForEnoughInputToStartAndThenSkipsNothing) {
  RisingReader reader(500 * QUANTUM);
  reader.available = 0;
  size_t waited = 0;
  while (render(reader, 1.5f) == 0) {
    EXPECT_EQ(outputAt(0), 0.0f);
    EXPECT_EQ(stretcher.heldFrames(), static_cast<double>(reader.position));
    reader.available += QUANTUM;
    ASSERT_LT(++waited, 200u);
  }
  EXPECT_GT(waited, 0u);
  EXPECT_NEAR(outputAt(0), valueOf(0), 1e-6f);
}

TEST_F(TimeStretcherTest, GoesOnWithTheNextFrameAfterRunningDry) {
  static constexpr size_t FRAMES = 200 * QUANTUM;
  RisingReader reader(FRAMES);
  size_t frame = 0;
  reader.available = 0;
  for (size_t quantum = 0; frame < FRAMES; ++quantum) {
    ASSERT_LT(quantum, 5000u);
    // Nothing for a while, then an odd number of frames.
    if (quantum % 20 == 0) {
      reader.available = std::min(FRAMES, reader.available + 999);
    }
    const size_t rendered = render(reader, 1.0f);
    for (size_t i = 0; i < QUANTUM; ++i) {
      ASSERT_EQ(outputAt(i), i < rendered ? valueOf(frame + i) : 0.0f) << "frame " << frame;
    }
    frame += rendered;
    ASSERT_EQ(isAtEnd(reader), frame == FRAMES);
  }
}

/// The input arrives just in time, so the end of what is there is always near.
TEST_F(TimeStretcherTest, KeepsUpWithAReaderThatIsNeverAhead) {
  static constexpr size_t QUANTA = 3000;
  // Never reached, not even at the fastest rate.
  static constexpr size_t FRAMES = 4 * QUANTA * QUANTUM;
  for (const float rate : {0.5f, 0.7f, 1.0f, 1.5f, 3.0f}) {
    for (const bool followsRate : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "rate " << rate << ", pitch follows " << followsRate);
      // Half a search window, a crossfade, and what a hop at the original speed is behind.
      const double tolerance = (0.02 + 0.01 * std::max(rate, 1.0f)) * SAMPLE_RATE;
      stretcher.configure(1, SAMPLE_RATE);
      stretcher.reset();
      RisingReader reader(FRAMES);
      reader.available = 0;
      double arrived = 0.0;
      size_t started = 0;
      for (size_t quantum = 0; quantum < QUANTA; ++quantum) {
        arrived += static_cast<double>(rate) * QUANTUM;
        reader.available = static_cast<size_t>(arrived);
        const size_t rendered = render(reader, rate, 0, followsRate ? rate : 1.0f);
        if (rendered == 0) {
          continue;
        }
        ++started;
        const double heard = static_cast<double>(reader.position) - stretcher.heldFrames();
        ASSERT_NEAR(outputAt(rendered - 1) * 65536.0, heard, tolerance) << quantum;
      }
      EXPECT_GT(started, 2000u);
    }
  }
}

TEST_F(TimeStretcherTest, ResetForgetsWhatWasRead) {
  RisingReader reader(500 * QUANTUM);
  for (size_t quantum = 0; quantum < 10; ++quantum) {
    render(reader, 1.5f);
  }
  stretcher.reset();
  EXPECT_EQ(stretcher.heldFrames(), 0.0);

  reader.position = 300 * QUANTUM;
  render(reader, 1.5f);
  EXPECT_NEAR(outputAt(0), valueOf(300 * QUANTUM), 1e-6f);
}

// NOLINTEND
