#include <test/src/core/sources/streamSource/StreamSourceNodeTest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

// NOLINTBEGIN

namespace audioapi {

/// Situation: the user listens to a podcast at double speed.
/// Expected: the position moves twice as fast.
TEST_F(StreamSourceNodeTest, PositionFollowsThePlaybackRate) {
  constexpr long QUANTA = 16;
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  renderQuanta(4);
  const long before = playedFrames(*streamSource);

  streamSource->setPlaybackRate(2.0F);
  renderQuanta(QUANTA);

  EXPECT_NEAR(
      playedFrames(*streamSource) - before, 2 * QUANTA * RENDER_QUANTUM_SIZE, RENDER_QUANTUM_SIZE);
}

/// Situation: the user switches a podcast between normal and higher speed several times.
/// Current: each return to normal speed leaves it 50 ms behind the sound. Not covered in JS.
/// Expected: the position stays that of the frames heard.
TEST_F(StreamSourceNodeTest, PositionStaysTrueAfterSpeedChanges) {
  constexpr int SPEED_CHANGES = 4;
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  for (int change = 0; change < SPEED_CHANGES; ++change) {
    streamSource->setPlaybackRate(1.5F);
    renderQuanta(8);
    waitForDecoder(*streamSource);
    // At rate 1 the output is the file itself, so it shows which frames are heard.
    streamSource->setPlaybackRate(1.0F);
    renderQuanta(4);
    waitForDecoder(*streamSource);
  }

  const long lastHeard = std::lround(renderQuanta(1).back() * FRAME_NUMBER_SCALE);

  EXPECT_NEAR(playedFrames(*streamSource), lastHeard, RENDER_QUANTUM_SIZE);
}

/// Situation: the user returns a looping song to normal speed just as it starts over.
/// Current: the position is up to 50 ms behind the sound. Not covered in JS.
/// Expected: the position is that of the frames heard after the restart.
TEST_F(StreamSourceNodeTest, PositionStaysTrueWhenTheSpeedChangesAtALoopRestart) {
  constexpr size_t FILE_FRAMES = 3000;
  StreamSourceOptions options;
  options.loop = true;
  options.playbackRate = 0.5F;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  waitForDecoder(*streamSource);
  streamSource->start(0);
  // The stretcher has read the restart but not played it yet.
  renderQuanta(32);

  streamSource->setPlaybackRate(1.0F);
  renderQuanta(4);
  const long lastHeard = std::lround(renderQuanta(1).back() * FRAME_NUMBER_SCALE);

  EXPECT_NEAR(playedFrames(*streamSource), lastHeard, RENDER_QUANTUM_SIZE);
}

/// Situation: the user speeds up a podcast, or a DJ app speeds up a record.
/// Expected: voices keep their pitch if it is preserved; otherwise it rises with the speed.
TEST_F(StreamSourceNodeTest, PreservesPitchDecidesWhetherSpeedChangesThePitch) {
  constexpr double TONE_HZ = 441.0;
  constexpr float RATE = 2.0F;
  constexpr size_t BLOCKS = 4;
  constexpr size_t QUANTA_PER_BLOCK = 16;
  std::vector<float> tone(SAMPLE_RATE);
  for (size_t frame = 0; frame < tone.size(); ++frame) {
    tone[frame] = static_cast<float>(0.5 * std::sin(2.0 * M_PI * TONE_HZ * frame / SAMPLE_RATE));
  }

  for (const bool preservesPitch : {true, false}) {
    SCOPED_TRACE(preservesPitch ? "pitch preserved" : "pitch follows the rate");
    StreamSourceOptions options;
    options.playbackRate = RATE;
    auto *streamSource = addStreamSource(tone, options);
    streamSource->setPreservesPitch(preservesPitch);
    streamSource->start(0);

    std::vector<float> heard;
    for (size_t block = 0; block < BLOCKS; ++block) {
      waitForDecoder(*streamSource);
      const auto samples = renderQuanta(QUANTA_PER_BLOCK);
      heard.insert(heard.end(), samples.begin(), samples.end());
    }
    size_t cycles = 0;
    for (size_t frame = 1; frame < heard.size(); ++frame) {
      cycles += heard[frame - 1] < 0.0F && heard[frame] >= 0.0F ? 1 : 0;
    }

    const double heardHz = static_cast<double>(cycles) * SAMPLE_RATE / heard.size();
    EXPECT_NEAR(heardHz, preservesPitch ? TONE_HZ : RATE * TONE_HZ, 0.05 * RATE * TONE_HZ);
    streamSource->stop(0);
    renderUntilEnded(*streamSource);
  }
}

/// Situation: a very short sound plays at almost normal speed.
/// Expected: it is heard whole instead of being lost in the stretcher.
TEST_F(StreamSourceNodeTest, ShortClipIsHeardAtANearUnitRate) {
  // Shorter than the stretcher's search window.
  constexpr size_t FILE_FRAMES = 1024;
  StreamSourceOptions options;
  options.playbackRate = 1.005F;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  streamSource->start(0);

  const auto heard = renderUntilEnded(*streamSource);

  ASSERT_TRUE(streamSource->hasEnded());
  ASSERT_FALSE(heard.empty());
  EXPECT_GE(heard.size(), static_cast<size_t>(FILE_FRAMES / options.playbackRate));
  EXPECT_NEAR(std::ranges::max(heard), static_cast<long>(FILE_FRAMES), 1);
}

/// Situation: a source is created with a rate the stretch buffer is too small for.
/// Expected: it plays at rate 1.
TEST_F(StreamSourceNodeTest, InitialRateAboveTheMaximumIsIgnored) {
  constexpr size_t FILE_FRAMES = 1000;
  StreamSourceOptions options;
  options.playbackRate = 100.0F;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  waitForDecoder(*streamSource);
  streamSource->start(0);

  EXPECT_EQ(renderUntilEnded(*streamSource).size(), FILE_FRAMES) << "not played at rate 1";
}

/// Situation: an app sets a negative, too high or NaN rate during playback.
/// Expected: the song plays on at its current speed.
TEST_F(StreamSourceNodeTest, UnsupportedRateIsIgnoredDuringPlayback) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);

  for (const float rate : {-1.0F, 100.0F, std::nanf("")}) {
    streamSource->setPlaybackRate(rate);
    const long before = playedFrames(*streamSource);
    renderQuanta(4);
    EXPECT_EQ(playedFrames(*streamSource) - before, 4 * RENDER_QUANTUM_SIZE) << "rate " << rate;
  }
}

/// Situation: the user speeds up a live radio stream, which has nothing to skip to.
/// Expected: it plays on at normal speed.
TEST_F(StreamSourceNodeTest, LiveSourceIgnoresThePlaybackRate) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  EXPECT_FALSE(streamSource->isLive());
  markAsLive(*streamSource);
  EXPECT_TRUE(streamSource->isLive());
  waitForDecoder(*streamSource);
  streamSource->start(0);

  streamSource->setPlaybackRate(2.0F);
  renderQuanta(4);

  EXPECT_EQ(playedFrames(*streamSource), 4 * RENDER_QUANTUM_SIZE);
}

/// Situation: the user turns the volume of the player down by half.
/// Expected: the sound is half as loud at once.
TEST_F(StreamSourceNodeTest, VolumeScalesTheSound) {
  auto *streamSource = addStreamSource(std::vector<float>(30000, 0.5F), {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  EXPECT_THAT(renderQuanta(1), ::testing::Each(0.5F));

  streamSource->setVolume(0.5F);

  EXPECT_THAT(renderQuanta(1), ::testing::Each(0.25F));
}

/// Situation: the user mutes a song and unmutes it later.
/// Expected: silence, then the song at the place it would have reached.
TEST_F(StreamSourceNodeTest, MutedSourceKeepsPlaying) {
  constexpr long MUTED_QUANTA = 16;
  StreamSourceOptions options;
  options.volume = 0.0F;
  auto *streamSource = addNumberedStreamSource(30000, options);
  waitForDecoder(*streamSource);
  streamSource->start(0);
  EXPECT_TRUE(isSilent(renderQuanta(MUTED_QUANTA)));

  streamSource->setVolume(1.0F);

  const auto samples = renderQuanta(1);
  EXPECT_EQ(
      std::lround(samples.front() * FRAME_NUMBER_SCALE), MUTED_QUANTA * RENDER_QUANTUM_SIZE + 1);
}

} // namespace audioapi

// NOLINTEND
