#include <audioapi/dsp/FrameReader.h>
#include <audioapi/dsp/TimeStretcher.h>
#include <audioapi/utils/AudioThreadAllocationGuard.h>
#include <audioapi/utils/Constants.h>
#include <gtest/gtest.h>

#include <algorithm>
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
  explicit RisingReader(size_t size) : size_(size) {}

  size_t read(DSPAudioBuffer &output, size_t frames) override {
    const size_t count = std::min(frames, size_ - position);
    for (size_t i = 0; i < count; ++i) {
      output.getChannel(0)->span()[i] = valueOf(position + i);
    }
    position += count;
    return count;
  }

  size_t position = 0;

 private:
  size_t size_;
};

} // namespace

class TimeStretcherTest : public ::testing::Test {
 protected:
  TimeStretcherTest() {
    stretcher.configure(1, SAMPLE_RATE);
  }

  bool render(FrameReader &reader, float rate, size_t offset = 0) {
    AudioThreadAllocationGuard::Scope guard;
    const bool hasEnded = stretcher.render(reader, output, offset, QUANTUM - offset, rate, 1.0f);
    EXPECT_EQ(guard.allocationViolations(), 0u);
    return hasEnded;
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
    hasEnded = render(reader, 1.0f);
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

// NOLINTEND
