#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/buffer/BufferProcessor.h>
#include <audioapi/utils/AudioThreadAllocationGuard.h>
#include <audioapi/utils/Constants.h>
#include <gtest/gtest.h>

#include <cstddef>
#include <memory>

using namespace audioapi;
// NOLINTBEGIN

namespace {

constexpr float SAMPLE_RATE = 48000.0f;
constexpr size_t QUANTUM = RENDER_QUANTUM_SIZE;
constexpr size_t FRAMES = 200 * QUANTUM;

/// Every frame has a value of its own, so the output tells which ones it is made of.
std::shared_ptr<AudioBuffer> makeRisingBuffer() {
  auto buffer = std::make_shared<AudioBuffer>(FRAMES, 1, SAMPLE_RATE);
  for (size_t i = 0; i < FRAMES; ++i) {
    buffer->getChannel(0)->span()[i] = static_cast<float>(i + 1) / 65536.0f;
  }
  return buffer;
}

} // namespace

/// With pitch correction the buffer is read ahead of time. At speed 1 the audio is copied, so
/// nothing may differ from playback without it: neither what is heard nor what is reported.
TEST(BufferProcessorTest, ReadingAheadCannotBeNoticed) {
  BufferProcessor plain(SAMPLE_RATE);
  BufferProcessor corrected(SAMPLE_RATE);
  corrected.enablePitchCorrection(1);
  for (auto *processor : {&plain, &corrected}) {
    (void)processor->exchangeContent(makeRisingBuffer());
    processor->setLoopStart(20.0 * QUANTUM / SAMPLE_RATE);
    processor->setLoopEnd(90.5 * QUANTUM / SAMPLE_RATE);
    processor->setLoop(true);
    processor->seek(7.0 / SAMPLE_RATE);
    processor->setDuration(500.0 * QUANTUM / SAMPLE_RATE);
  }

  DSPAudioBuffer expected(QUANTUM, 1, SAMPLE_RATE);
  DSPAudioBuffer output(QUANTUM, 1, SAMPLE_RATE);
  int loops = 0;
  bool hasEnded = false;
  for (size_t quantum = 0; !hasEnded; ++quantum) {
    ASSERT_LT(quantum, 501u);
    // Each of these comes shortly before the loop ends, when the next pass has been read already.
    if (quantum == 85) {
      plain.setLoopEnd(120.0 * QUANTUM / SAMPLE_RATE);
      corrected.setLoopEnd(120.0 * QUANTUM / SAMPLE_RATE);
    }
    if (quantum == 215) {
      plain.setLoopStart(60.0 * QUANTUM / SAMPLE_RATE);
      corrected.setLoopStart(60.0 * QUANTUM / SAMPLE_RATE);
    }
    if (quantum == 335) {
      plain.setLoop(false);
      corrected.setLoop(false);
    }

    AudioThreadAllocationGuard::Scope guard;
    hasEnded = plain.process(expected, 0, QUANTUM, 1.0f, 1.0f);
    ASSERT_EQ(corrected.process(output, 0, QUANTUM, 1.0f, 1.0f), hasEnded) << quantum;
    ASSERT_EQ(guard.allocationViolations(), 0u);
    for (size_t i = 0; i < QUANTUM; ++i) {
      ASSERT_EQ(output.getChannel(0)->span()[i], expected.getChannel(0)->span()[i])
          << "quantum " << quantum << " frame " << i;
    }
    ASSERT_EQ(corrected.getTime(), plain.getTime()) << quantum;
    const int heardLoops = plain.takeLoops();
    ASSERT_EQ(corrected.takeLoops(), heardLoops) << quantum;
    loops += heardLoops;
  }
  EXPECT_GE(loops, 2);
}

// NOLINTEND
