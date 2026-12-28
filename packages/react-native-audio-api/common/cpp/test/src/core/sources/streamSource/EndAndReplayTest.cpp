#include <test/src/core/sources/streamSource/StreamSourceNodeTest.h>

#include <algorithm>
#include <cstddef>
#include <vector>

// NOLINTBEGIN

namespace audioapi {

/// Situation: the song finishes and nobody touches the player.
/// Expected: silence, with the position at the duration.
TEST_F(StreamSourceNodeTest, EndedTrackIsSilentAndStaysAtItsEnd) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->start(0);
  renderUntilEnded(*streamSource);
  ASSERT_TRUE(streamSource->hasEnded());

  EXPECT_TRUE(isSilent(renderQuanta(8)));
  EXPECT_EQ(streamSource->getCurrentTime(), streamSource->getDuration());
}

/// Situation: a song that does not preserve pitch reaches its end.
/// Expected: its last frame is heard too.
TEST_F(StreamSourceNodeTest, LinearStretcherPlaysItsPendingFrameAtTheEnd) {
  // The linear stretcher reads one frame ahead: the first quantum takes all 129 and plays 128.
  constexpr size_t FILE_FRAMES = RENDER_QUANTUM_SIZE + 1;
  StreamSourceOptions options;
  options.preservesPitch = false;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  streamSource->start(0);

  const auto heard = renderUntilEnded(*streamSource);

  ASSERT_TRUE(streamSource->hasEnded());
  EXPECT_EQ(std::ranges::max(heard), static_cast<long>(FILE_FRAMES));
}

/// Situation: the user pauses a slowed-down song in its last moments.
/// Expected: the rest is heard after resuming.
TEST_F(StreamSourceNodeTest, PausingHoldsTheTailUntilPlaybackResumes) {
  StreamSourceOptions options;
  options.playbackRate = 0.5F;
  auto *streamSource = addNumberedStreamSource(4000, options);
  streamSource->start(0);
  renderUntil([&](const std::vector<long> &) { return isDrainingTail(*streamSource); });
  ASSERT_TRUE(isDrainingTail(*streamSource));

  streamSource->pause();
  std::vector<long> heardWhilePaused;
  for (int quantum = 0; quantum < 64; ++quantum) {
    renderQuantumInto(heardWhilePaused);
  }
  ASSERT_FALSE(streamSource->hasEnded());
  EXPECT_LE(heardWhilePaused.size(), static_cast<size_t>(RENDER_QUANTUM_SIZE)) << "only the fade";

  streamSource->start(0);
  const auto tail = renderUntilEnded(*streamSource);
  EXPECT_TRUE(streamSource->hasEnded());
  EXPECT_GT(tail.size(), static_cast<size_t>(2 * RENDER_QUANTUM_SIZE)) << "more than a fade";
}

/// Situation: the playback rate is set to 0 in the last moments of a song.
/// Expected: the rest is heard once the rate is above 0 again.
TEST_F(StreamSourceNodeTest, RateZeroHoldsTheTailUntilTheRateIsNonzero) {
  StreamSourceOptions options;
  options.playbackRate = 0.5F;
  auto *streamSource = addNumberedStreamSource(4000, options);
  streamSource->start(0);
  renderUntil([&](const std::vector<long> &) { return isDrainingTail(*streamSource); });
  ASSERT_TRUE(isDrainingTail(*streamSource));

  streamSource->setPlaybackRate(0.0F);
  std::vector<long> heardWhileHeld;
  for (int quantum = 0; quantum < 8; ++quantum) {
    renderQuantumInto(heardWhileHeld);
  }
  ASSERT_FALSE(streamSource->hasEnded());
  EXPECT_LE(heardWhileHeld.size(), static_cast<size_t>(RENDER_QUANTUM_SIZE)) << "only the fade";

  streamSource->setPlaybackRate(0.5F);
  const auto tail = renderUntilEnded(*streamSource);
  EXPECT_TRUE(streamSource->hasEnded());
  EXPECT_GT(tail.size(), static_cast<size_t>(2 * RENDER_QUANTUM_SIZE)) << "more than a fade";
}

/// Situation: a source held at rate 0 in its last moments is stopped.
/// Expected: it finishes instead of being held forever.
TEST_F(StreamSourceNodeTest, StopTakesEffectWhileRateZeroHoldsTheTail) {
  StreamSourceOptions options;
  options.playbackRate = 0.5F;
  auto *streamSource = addNumberedStreamSource(4000, options);
  streamSource->start(0);
  renderUntil([&](const std::vector<long> &) { return isDrainingTail(*streamSource); });
  ASSERT_TRUE(isDrainingTail(*streamSource));

  streamSource->setPlaybackRate(0.0F);
  streamSource->stop(0);
  renderUntilEnded(*streamSource);

  EXPECT_TRUE(streamSource->isFinished());
}

/// Situation: the song finishes and the user taps play.
/// Current: the node stays silent. Covered in JS, which creates a new node after every end.
/// Expected: the same node replays from the beginning.
TEST_F(StreamSourceNodeTest, StartAfterTheEndReplaysFromTheBeginning) {
  auto *streamSource = addNumberedStreamSource(3000, {});
  streamSource->start(0);
  renderUntilEnded(*streamSource);
  ASSERT_TRUE(streamSource->hasEnded());

  streamSource->start(0);

  expectPlayedFrom(renderUntilHeard(1000), 0);
}

/// Situation: the user drags the playhead back just as the song runs out.
/// Current: the seek is lost. Covered in JS only once it has handled `ended`.
/// Expected: the position moves to the target, and only the next start() plays from there.
TEST_F(StreamSourceNodeTest, SeekAfterTheEndSetsWhereTheReplayStarts) {
  constexpr long TARGET_FRAME = SAMPLE_RATE / 4;
  constexpr double TARGET_TIME = static_cast<double>(TARGET_FRAME) / SAMPLE_RATE;
  auto *streamSource = addNumberedStreamSource(30000, {});
  streamSource->start(0);
  renderUntilEnded(*streamSource);
  ASSERT_TRUE(streamSource->hasEnded());

  streamSource->seekToTime(TARGET_TIME);

  EXPECT_DOUBLE_EQ(streamSource->getCurrentTime(), TARGET_TIME);
  EXPECT_FALSE(streamSource->hasEnded());
  EXPECT_TRUE(isSilent(renderQuanta(8)));

  streamSource->start(0);
  expectPlayedFrom(renderUntilHeard(1000), TARGET_FRAME);
}

/// Situation: the user replays the song while its `ended` event still waits in the JS queue.
/// Current: hasEnded() stays true. Not covered in JS: the stale event stops the tag.
/// Expected: hasEnded() is false once the node plays again.
TEST_F(StreamSourceNodeTest, ReplayingClearsHasEnded) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  streamSource->start(0);
  renderUntilEnded(*streamSource);
  ASSERT_TRUE(streamSource->hasEnded());

  streamSource->start(0);
  renderUntilHeard(300);

  EXPECT_FALSE(streamSource->hasEnded());
}

} // namespace audioapi

// NOLINTEND
