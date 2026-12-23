#include <test/src/core/sources/streamSource/StreamSourceNodeTest.h>

#include <cmath>
#include <cstddef>
#include <vector>

// NOLINTBEGIN

namespace audioapi {

/// Situation: a song or an ambient sound plays on repeat.
/// Expected: the first frame follows the last one without a gap.
TEST_F(StreamSourceNodeTest, LoopRestartFollowsTheLastFrameWithoutAGap) {
  // Not a whole number of quanta, so restarts arrive part-way through one.
  constexpr size_t FILE_FRAMES = 300;
  constexpr size_t QUANTA = 20;
  // At rate 1 both the passthrough and the linear stretcher reproduce their input.
  for (const bool preservesPitch : {true, false}) {
    SCOPED_TRACE(preservesPitch ? "passthrough" : "linear stretcher");
    StreamSourceOptions options;
    options.loop = true;
    options.preservesPitch = preservesPitch;
    auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
    waitForDecoder(*streamSource);
    streamSource->start(0);

    const auto samples = renderQuanta(QUANTA);

    // The linear stretcher fades in from silence over the first quantum.
    for (size_t frame = RENDER_QUANTUM_SIZE; frame < samples.size(); ++frame) {
      ASSERT_EQ(
          std::lround(samples[frame] * FRAME_NUMBER_SCALE),
          static_cast<long>(frame % FILE_FRAMES + 1))
          << "at output frame " << frame;
    }
    EXPECT_NEAR(streamSource->getCurrentTime() * SAMPLE_RATE, samples.size() % FILE_FRAMES, 1.0);
    streamSource->stop(0);
    renderUntilEnded(*streamSource);
  }
}

/// Situation: a song plays on repeat at another speed.
/// Expected: the restart is as smooth as the rest: no fade.
TEST_F(StreamSourceNodeTest, LoopRestartDoesNotResetTheStretcher) {
  constexpr size_t FILE_FRAMES = 3000;
  // A constant signal, which a reset would fade in again.
  constexpr float LEVEL = 0.5F;
  StreamSourceOptions options;
  options.loop = true;
  options.playbackRate = 1.5F;
  auto *streamSource = addStreamSource(std::vector<float>(FILE_FRAMES, LEVEL), options);
  waitForDecoder(*streamSource);
  streamSource->start(0);

  renderQuanta(8);
  const auto samples = renderQuanta(16);

  for (size_t frame = 0; frame < samples.size(); ++frame) {
    ASSERT_NEAR(samples[frame], LEVEL, 1e-3F) << "at frame " << frame;
  }
}

/// Situation: a slowed-down song starts over, and the UI shows its position.
/// Expected: the position returns to 0 when the restart is heard, not when it is decoded.
TEST_F(StreamSourceNodeTest, PositionWrapsWhenTheLoopRestartIsHeard) {
  constexpr size_t FILE_FRAMES = 3000;
  constexpr size_t FRAMES_PER_QUANTUM = RENDER_QUANTUM_SIZE / 2;
  StreamSourceOptions options;
  options.loop = true;
  options.playbackRate = 0.5F;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  waitForDecoder(*streamSource);
  streamSource->start(0);

  for (size_t quantum = 1; quantum <= 80; ++quantum) {
    renderQuanta(1);
    ASSERT_NEAR(
        streamSource->getCurrentTime() * SAMPLE_RATE,
        static_cast<double>(quantum * FRAMES_PER_QUANTUM % FILE_FRAMES),
        0.01)
        << "after quantum " << quantum;
  }
}

/// Situation: a very short sound loops at a low speed.
/// Expected: the position keeps wrapping instead of growing forever.
TEST_F(StreamSourceNodeTest, PositionStaysBoundedWhenAVeryShortFileLoops) {
  // Shorter than the stretcher's warm-up, so it restarts again before a restart is heard.
  constexpr size_t FILE_FRAMES = 1000;
  StreamSourceOptions options;
  options.loop = true;
  options.playbackRate = 0.5F;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  waitForDecoder(*streamSource);
  streamSource->start(0);

  for (size_t quantum = 0; quantum < 80; ++quantum) {
    renderQuanta(1);
    ASSERT_LT(streamSource->getCurrentTime() * SAMPLE_RATE, 5.0 * FILE_FRAMES);
  }
}

/// Situation: the user turns repeat on during the last notes.
/// Current: the end is already decoded, up to 190 ms ahead: the song stops. Not covered in JS.
/// Expected: the song repeats: that is decided when its end is heard.
TEST_F(StreamSourceNodeTest, LoopTurnedOnDuringTheLastNotesRepeatsTheTrack) {
  constexpr size_t FILE_FRAMES = 1000;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);

  streamSource->setLoop(true);
  const auto heard = renderUntilEndedOrHeard(*streamSource, 2 * FILE_FRAMES);

  EXPECT_FALSE(streamSource->hasEnded());
  EXPECT_GE(heard.size(), 2 * FILE_FRAMES);
}

/// Situation: the user turns repeat off while a short sound loops.
/// Current: the repeats decoded ahead still play, several if it is short. Not covered in JS.
/// Expected: playback stops at the next end.
TEST_F(StreamSourceNodeTest, LoopTurnedOffStopsAtTheNextEnd) {
  constexpr size_t FILE_FRAMES = 1000;
  StreamSourceOptions options;
  options.loop = true;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  waitForDecoder(*streamSource);
  streamSource->start(0);

  streamSource->setLoop(false);
  const auto heard = renderUntilEndedOrHeard(*streamSource, 4 * FILE_FRAMES);

  EXPECT_TRUE(streamSource->hasEnded());
  EXPECT_EQ(heard.size(), FILE_FRAMES);
}

} // namespace audioapi

// NOLINTEND
