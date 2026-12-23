#include <test/src/core/sources/streamSource/FakeDecoders.h>
#include <test/src/core/sources/streamSource/StreamSourceNodeTest.h>

#include <cstddef>
#include <future>
#include <memory>
#include <variant>
#include <vector>

// NOLINTBEGIN

namespace audioapi {

/// Situation: a playlist advances when a song ends.
/// Expected: one `ended` event, or the playlist would skip a song.
TEST_F(StreamSourceNodeTest, EndIsReportedOnce) {
  const auto ended = recordEvents(AudioEvent::ENDED);
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->assignOnEndedCallbackId(1);
  streamSource->start(0);
  EXPECT_TRUE(ended->empty());

  renderUntilEnded(*streamSource);
  renderQuanta(32);

  EXPECT_EQ(ended->size(), 1U);
}

/// Situation: a progress bar follows the song.
/// Expected: one event at once, then one every 250 ms.
TEST_F(StreamSourceNodeTest, PositionIsReportedFourTimesASecond) {
  const auto reported = recordEvents(AudioEvent::POSITION_CHANGED);
  auto *streamSource = addNumberedStreamSource(2 * SAMPLE_RATE, {});
  streamSource->assignOnPositionChangedCallbackId(1);
  streamSource->start(0);

  while (playedFrames(*streamSource) < SAMPLE_RATE) {
    waitForDecoder(*streamSource);
    renderQuanta(32);
  }

  // One at once, so the UI does not wait for the first interval.
  ASSERT_GE(reported->size(), 4U);
  EXPECT_LE(reported->size(), 6U);
  double previous = -ON_POSITION_CHANGED_INTERVAL;
  for (const auto &payload : *reported) {
    const double position = std::get<DoubleValuePayload>(payload).value;
    EXPECT_NEAR(position - previous, ON_POSITION_CHANGED_INTERVAL, 0.01);
    previous = position;
  }
}

/// Situation: the user seeks and watches the progress bar.
/// Expected: the new position is reported as soon as it plays, not up to 250 ms later.
TEST_F(StreamSourceNodeTest, FinishedSeekReportsItsPositionAtOnce) {
  constexpr double TARGET_TIME = 0.25;
  auto *streamSource = addNumberedStreamSource(30000, {});
  streamSource->assignOnPositionChangedCallbackId(1);
  waitForDecoder(*streamSource);
  streamSource->start(0);
  renderQuanta(4);
  const auto reported = recordEvents(AudioEvent::POSITION_CHANGED);

  streamSource->seekToTime(TARGET_TIME);
  waitForDecoder(*streamSource);
  renderQuanta(1);

  ASSERT_EQ(reported->size(), 1U);
  EXPECT_NEAR(std::get<DoubleValuePayload>(reported->front()).value, TARGET_TIME, 0.01);
}

/// Situation: the network stalls, first for a moment and then for longer.
/// Expected: one event after 100 ms without data and one when it plays again.
TEST_F(StreamSourceNodeTest, OnlyARealStallIsReported) {
  constexpr size_t READABLE_FRAMES = 1024;
  constexpr auto STALL_QUANTA =
      static_cast<size_t>(ON_BUFFERING_STATE_DEBOUNCE_INTERVAL * SAMPLE_RATE / RENDER_QUANTUM_SIZE);
  std::promise<void> connection;
  const auto stalls = recordEvents(AudioEvent::BUFFERING_STATE_CHANGE);
  auto *streamSource = addNumberedStreamSource(30000, {});
  streamSource->assignOnBufferingStateChangeCallbackId(1);
  replaceDecoder(
      *streamSource,
      std::make_unique<StallingDecoder>(
          SAMPLE_RATE, READABLE_FRAMES, connection.get_future().share()));
  streamSource->start(0);
  renderUntilHeard(READABLE_FRAMES);

  renderQuanta(STALL_QUANTA / 2);
  EXPECT_TRUE(stalls->empty()) << "a short gap is not a stall";
  renderQuanta(STALL_QUANTA);
  EXPECT_EQ(stalls->size(), 1U);
  EXPECT_TRUE(streamSource->isBuffering());

  connection.set_value();
  renderUntil([&](const std::vector<long> &) { return !streamSource->isBuffering(); });

  ASSERT_EQ(stalls->size(), 2U);
  EXPECT_TRUE(std::get<BoolValuePayload>(stalls->front()).value);
  EXPECT_FALSE(std::get<BoolValuePayload>(stalls->back()).value);
}

/// Situation: the user pauses while the song is buffering.
/// Expected: the spinner goes away: a paused song is not stalled.
TEST_F(StreamSourceNodeTest, PauseEndsAReportedStall) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->assignOnBufferingStateChangeCallbackId(1);
  streamSource->start(0);
  reportStall(*streamSource);
  ASSERT_TRUE(streamSource->isBuffering());

  streamSource->pause();

  EXPECT_FALSE(streamSource->isBuffering());
}

/// Situation: the rate is set to 0 while the song is buffering.
/// Expected: the spinner goes away: a held song is not stalled.
TEST_F(StreamSourceNodeTest, RateZeroEndsAReportedStall) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->assignOnBufferingStateChangeCallbackId(1);
  reportStall(*streamSource);
  ASSERT_TRUE(streamSource->isBuffering());

  streamSource->setPlaybackRate(0.0F);

  EXPECT_FALSE(streamSource->isBuffering());
}

} // namespace audioapi

// NOLINTEND
