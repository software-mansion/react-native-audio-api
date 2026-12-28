#include <test/src/core/sources/streamSource/StreamSourceNodeTest.h>

#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

// NOLINTBEGIN

namespace audioapi {

/// Situation: the user drags the playhead during playback.
/// Expected: playback goes on from exactly the target.
TEST_F(StreamSourceNodeTest, SeekContinuesFromTheTargetFrame) {
  constexpr long TARGET_FRAME = SAMPLE_RATE / 4;
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  ASSERT_GE(renderUntilHeard(300).size(), 300U);

  streamSource->seekToTime(static_cast<double>(TARGET_FRAME) / SAMPLE_RATE);
  waitForDecoder(*streamSource);

  expectPlayedFrom(renderUntilHeard(1000), TARGET_FRAME);
}

/// Situation: an app restores a saved position before the user taps play.
/// Expected: silence until start(), which plays from that position.
TEST_F(StreamSourceNodeTest, SeekBeforeTheFirstStartSetsWherePlaybackBegins) {
  constexpr long TARGET_FRAME = SAMPLE_RATE / 4;
  auto *streamSource = addNumberedStreamSource(30000, {});

  streamSource->seekToTime(static_cast<double>(TARGET_FRAME) / SAMPLE_RATE);
  waitForDecoder(*streamSource);
  EXPECT_TRUE(isSilent(renderQuanta(4)));

  streamSource->start(0);
  expectPlayedFrom(renderUntilHeard(1000), TARGET_FRAME);
}

/// Situation: the user drags the playhead of a paused song.
/// Expected: silence until start(), which plays from the target.
TEST_F(StreamSourceNodeTest, SeekWhilePausedStaysSilentUntilPlaybackResumes) {
  constexpr long TARGET_FRAME = SAMPLE_RATE / 4;
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  renderQuanta(4);
  streamSource->pause();
  renderQuanta(1); // The fade out.

  streamSource->seekToTime(static_cast<double>(TARGET_FRAME) / SAMPLE_RATE);
  waitForDecoder(*streamSource);
  EXPECT_TRUE(isSilent(renderQuanta(4)));

  streamSource->start(0);
  expectPlayedFrom(renderUntilHeard(1000), TARGET_FRAME);
}

/// Situation: the user seeks while the playback rate is 0.
/// Expected: the position moves to the target although nothing plays.
TEST_F(StreamSourceNodeTest, SeekAtPlaybackRateZeroMovesTheHeldPlayhead) {
  constexpr size_t FILE_FRAMES = 30000;
  constexpr double TARGET_TIME = 0.25;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, {});
  streamSource->start(0);
  ASSERT_GE(renderUntilHeard(300).size(), 300U);

  streamSource->setPlaybackRate(0.0F);
  streamSource->seekToTime(TARGET_TIME);
  renderUntil(
      [&](const std::vector<long> &) { return streamSource->getCurrentTime() == TARGET_TIME; });

  EXPECT_EQ(streamSource->getCurrentTime(), TARGET_TIME);
}

/// Situation: the user taps "back 10 s" in the first seconds of a song.
/// Expected: the seek goes to the start, not to a negative position.
TEST_F(StreamSourceNodeTest, SeekBeforeTheStartReportsTheStart) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  // Holds the playhead, so the position stays where the seek put it.
  streamSource->setPlaybackRate(0.0F);
  streamSource->start(0);

  // Away from the start first, where the position already is zero.
  for (const auto &[target, reported] : {std::pair{0.25, 0.25}, {-1.0, 0.0}}) {
    streamSource->seekToTime(target);
    waitForDecoder(*streamSource);
    renderQuanta(1);
    EXPECT_EQ(streamSource->getCurrentTime(), reported);
  }
}

/// Situation: the user taps "forward 10 s" in the last seconds of a song.
/// Expected: the song ends, with the position at its duration.
TEST_F(StreamSourceNodeTest, SeekPastTheEndEndsTheTrack) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  renderQuanta(4);

  streamSource->seekToTime(100.0);
  renderUntilEnded(*streamSource);

  EXPECT_TRUE(streamSource->hasEnded());
  EXPECT_EQ(streamSource->getCurrentTime(), streamSource->getDuration());
}

/// Situation: the user seeks to the very end of a slowed-down song.
/// Expected: the audio still held from before the seek is dropped, not played.
TEST_F(StreamSourceNodeTest, SeekToTheEndDropsTheAudioHeldFromBeforeIt) {
  for (const bool preservesPitch : {true, false}) {
    SCOPED_TRACE(preservesPitch ? "WSOLA stretcher" : "linear stretcher");
    StreamSourceOptions options;
    options.preservesPitch = preservesPitch;
    options.playbackRate = 0.5F;
    auto *streamSource = addStreamSource(std::vector<float>(30000, 0.5F), options);
    waitForDecoder(*streamSource);
    streamSource->start(0);
    ASSERT_NE(renderQuanta(32).back(), 0.0F);

    streamSource->seekToTime(streamSource->getDuration());
    waitForDecoder(*streamSource);

    // The first quantum fades out from the last sample played.
    EXPECT_EQ(renderQuanta(1).back(), 0.0F);
    EXPECT_EQ(streamSource->getCurrentTime(), streamSource->getDuration());
    EXPECT_TRUE(renderUntilEnded(*streamSource).empty());
    EXPECT_TRUE(streamSource->hasEnded());
  }
}

/// Situation: the server refuses a seek.
/// Expected: the song plays on without a gap.
TEST_F(StreamSourceNodeTest, RejectedSeekContinuesFromThePlayingPosition) {
  // At rate 0.5 a quantum reads half a decoder chunk, so the seek lands with part of one unread, and
  // the output steps by at most one frame number per sample while playback is continuous.
  constexpr size_t FILE_FRAMES = 30000;
  StreamSourceOptions options;
  options.preservesPitch = false;
  options.playbackRate = 0.5F;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  waitForDecoder(*streamSource);
  streamSource->start(0);
  const auto heardBefore = renderUntilHeard(300);
  ASSERT_GE(heardBefore.size(), 300U);

  // Every decoder backend rejects a seek to a non-finite time.
  streamSource->seekToTime(std::nan(""));
  waitForDecoder(*streamSource);
  const auto heard = renderUntilHeard(1000);

  ASSERT_GE(heard.size(), 1000U);
  EXPECT_GE(heard[FADED_FRAMES], heardBefore.back());
  EXPECT_LE(heard[FADED_FRAMES], heardBefore.back() + static_cast<long>(FADED_FRAMES));
  for (size_t frame = FADED_FRAMES + 1; frame < heard.size(); ++frame) {
    const long step = heard[frame] - heard[frame - 1];
    ASSERT_TRUE(step == 0 || step == 1)
        << "jumped from " << heard[frame - 1] << " to " << heard[frame] << " at frame " << frame;
  }
}

/// Situation: the server refuses a seek.
/// Expected: the position is the one playing, not the refused target.
TEST_F(StreamSourceNodeTest, RejectedSeekReportsThePlayingPosition) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  renderQuanta(4);

  streamSource->seekToTime(std::nan(""));
  waitForDecoder(*streamSource);
  renderQuanta(1);

  EXPECT_NEAR(
      streamSource->getCurrentTime() * SAMPLE_RATE, 5.0 * RENDER_QUANTUM_SIZE, RENDER_QUANTUM_SIZE);
}

/// Situation: the user scrubs through a remote song, where each seek takes a while.
/// Current: the old position is reported. JS shows the target itself, until a late event undoes it.
/// Expected: the latest target is reported at once.
TEST_F(StreamSourceNodeTest, PendingSeekIsReportedAsThePosition) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  renderQuanta(4);

  // A scrub: the last target counts, whichever of them the decoder has got to.
  for (const double target : {0.5, 0.1, 0.25}) {
    streamSource->seekToTime(target);
    EXPECT_DOUBLE_EQ(streamSource->getCurrentTime(), target);
  }
}

} // namespace audioapi

// NOLINTEND
