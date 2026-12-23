#include <test/src/core/sources/streamSource/FakeDecoders.h>
#include <test/src/core/sources/streamSource/StreamSourceNodeTest.h>

#include <cmath>
#include <cstddef>
#include <future>
#include <memory>
#include <vector>

// NOLINTBEGIN

namespace audioapi {

/// Situation: the user plays a song from start to end.
/// Expected: every frame is heard once and in order.
TEST_F(StreamSourceNodeTest, PlaysEveryFrameOfTheFileOnceAndInOrder) {
  constexpr size_t FILE_FRAMES = 1000;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);

  const auto heard = renderUntilEnded(*streamSource);

  ASSERT_TRUE(streamSource->hasEnded());
  ASSERT_EQ(heard.size(), FILE_FRAMES);
  for (size_t frame = 0; frame < FILE_FRAMES; ++frame) {
    ASSERT_EQ(heard[frame], static_cast<long>(frame + 1)) << "at output frame " << frame;
  }
}

/// Situation: the song is in stereo.
/// Expected: left and right are not swapped or mixed.
TEST_F(StreamSourceNodeTest, PlaysBothChannelsOfAStereoFile) {
  constexpr size_t FILE_FRAMES = 1000;
  std::vector<float> interleaved;
  for (size_t frame = 0; frame < FILE_FRAMES; ++frame) {
    interleaved.insert(interleaved.end(), {0.25F, 0.5F});
  }
  auto *streamSource = addStreamSource(interleaved, {}, SAMPLE_RATE, 2);
  waitForDecoder(*streamSource);
  streamSource->start(0);

  DSPAudioBuffer out(RENDER_QUANTUM_SIZE, 2, static_cast<float>(SAMPLE_RATE));
  context->processGraph(&out, RENDER_QUANTUM_SIZE);

  EXPECT_THAT(out.getChannel(0)->span(), ::testing::Each(0.25F));
  EXPECT_THAT(out.getChannel(1)->span(), ::testing::Each(0.5F));
}

/// Situation: the file has a lower sample rate than the device.
/// Expected: it plays at its own speed and reports its own duration.
TEST_F(StreamSourceNodeTest, FileOfAnotherSampleRateKeepsItsLength) {
  constexpr int FILE_SAMPLE_RATE = SAMPLE_RATE / 2;
  // Short enough to be decoded as a whole before playback starts.
  constexpr double LENGTH = 0.1;
  const std::vector<float> samples(static_cast<size_t>(LENGTH * FILE_SAMPLE_RATE), 0.5F);
  auto *streamSource = addStreamSource(samples, {}, FILE_SAMPLE_RATE);
  EXPECT_NEAR(streamSource->getDuration(), LENGTH, 0.001);
  waitForDecoder(*streamSource);
  streamSource->start(0);

  const auto heard = renderUntilEnded(*streamSource);

  ASSERT_TRUE(streamSource->hasEnded());
  EXPECT_NEAR(heard.size(), LENGTH * SAMPLE_RATE, FADED_FRAMES);
}

/// Situation: playback is scheduled for a later time.
/// Expected: silence until that time, with the position at the start.
TEST_F(StreamSourceNodeTest, StartTimeInTheFutureIsWaitedFor) {
  constexpr size_t SILENT_QUANTA = 10;
  auto *streamSource = addNumberedStreamSource(1000, {});
  waitForDecoder(*streamSource);

  streamSource->start(static_cast<double>(SILENT_QUANTA * RENDER_QUANTUM_SIZE) / SAMPLE_RATE);

  EXPECT_TRUE(isSilent(renderQuanta(SILENT_QUANTA)));
  EXPECT_EQ(streamSource->getCurrentTime(), 0.0);
  EXPECT_FALSE(isSilent(renderQuanta(1)));
}

/// Situation: playback is scheduled for a moment inside a quantum.
/// Current: it starts up to 3 ms early, at the quantum. Not heard: JS never asks for such a time.
/// Expected: the first frame is heard at exactly that moment.
TEST_F(StreamSourceNodeTest, StartTimeInsideAQuantumIsExact) {
  constexpr size_t SILENT_FRAMES = 64;
  auto *streamSource = addNumberedStreamSource(1000, {});
  waitForDecoder(*streamSource);

  streamSource->start(static_cast<double>(SILENT_FRAMES) / SAMPLE_RATE);
  const auto samples = renderQuanta(1);

  for (size_t frame = 0; frame < samples.size(); ++frame) {
    const long expected = frame < SILENT_FRAMES ? 0 : static_cast<long>(frame - SILENT_FRAMES + 1);
    ASSERT_EQ(std::lround(samples[frame] * FRAME_NUMBER_SCALE), expected) << "at frame " << frame;
  }
}

/// Situation: the user pauses a song and plays it again later.
/// Expected: silence while paused, then the very next frame.
TEST_F(StreamSourceNodeTest, PausedSourceIsSilentAndContinuesWhereItStopped) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  renderQuanta(8);

  streamSource->pause();
  renderQuanta(1); // The fade out.
  const long pausedAt = playedFrames(*streamSource);
  EXPECT_TRUE(isSilent(renderQuanta(32)));
  EXPECT_EQ(playedFrames(*streamSource), pausedAt);

  streamSource->start(0);
  expectPlayedFrom(renderUntilHeard(1000), pausedAt);
}

/// Situation: JS starts a source again to be sure it plays, for example after an outdated `ended`.
/// Expected: a source that already plays goes on as if nothing happened.
TEST_F(StreamSourceNodeTest, StartingAPlayingSourceChangesNothing) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  const auto before = renderQuanta(4);

  streamSource->start(context->getCurrentTime());
  const auto after = renderQuanta(4);

  EXPECT_EQ(
      std::lround(after.front() * FRAME_NUMBER_SCALE),
      std::lround(before.back() * FRAME_NUMBER_SCALE) + 1);
  EXPECT_EQ(playedFrames(*streamSource), 8 * RENDER_QUANTUM_SIZE);
}

/// Situation: the user pauses, resumes and seeks, and the network runs dry.
/// Expected: the sound fades at every gap instead of clicking.
TEST_F(StreamSourceNodeTest, GapsInPlaybackDoNotClick) {
  // A constant signal, so any step steeper than a fade over one quantum is a click.
  constexpr float LEVEL = 0.5F;
  constexpr float FADE_STEP = LEVEL / static_cast<float>(RENDER_QUANTUM_SIZE);
  auto *streamSource = addStreamSource(std::vector<float>(10 * SAMPLE_RATE, LEVEL), {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  float previous = renderQuanta(2).back();
  ASSERT_EQ(previous, LEVEL);

  const auto expectNoClick = [&](const char *gap, size_t quantumCount) {
    SCOPED_TRACE(gap);
    for (const float sample : renderQuanta(quantumCount)) {
      ASSERT_LE(std::abs(sample - previous), 1.01F * FADE_STEP);
      previous = sample;
    }
  };

  streamSource->seekToTime(5.0);
  expectNoClick("seek pending", 1);
  waitForDecoder(*streamSource);
  expectNoClick("seek landing", 8);

  streamSource->pause();
  expectNoClick("pause", 4);
  streamSource->start(0);
  expectNoClick("resume", 8);
  ASSERT_TRUE(streamSource->isPlaying());

  // More than the frame channel holds, faster than the decoder refills it.
  expectNoClick("decoder running dry", 3 * static_cast<size_t>(decoding::FRAME_CHANNEL_CAPACITY));
  waitForDecoder(*streamSource);
  expectNoClick("decoder back", 8);
}

/// Situation: playback is given a stop time.
/// Expected: the source finishes at that time.
TEST_F(StreamSourceNodeTest, StopTimeEndsPlayback) {
  constexpr size_t PLAYED_FRAMES = 4 * RENDER_QUANTUM_SIZE;
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  streamSource->stop(static_cast<double>(PLAYED_FRAMES) / SAMPLE_RATE);

  const auto heard = renderUntilEnded(*streamSource);

  EXPECT_TRUE(streamSource->isFinished());
  EXPECT_NEAR(heard.size(), PLAYED_FRAMES, RENDER_QUANTUM_SIZE);
}

/// Situation: playback is given a stop time inside a quantum.
/// Current: it stops up to 3 ms late, at the end of the quantum. Not heard: JS only stops at once.
/// Expected: the last frame is heard right before exactly that moment.
TEST_F(StreamSourceNodeTest, StopTimeInsideAQuantumIsExact) {
  constexpr size_t PLAYED_FRAMES = RENDER_QUANTUM_SIZE + 64;
  auto *streamSource = addNumberedStreamSource(1000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  streamSource->stop(static_cast<double>(PLAYED_FRAMES) / SAMPLE_RATE);

  const auto samples = renderQuanta(3);

  for (size_t frame = 0; frame < samples.size(); ++frame) {
    const long expected = frame < PLAYED_FRAMES ? static_cast<long>(frame + 1) : 0;
    ASSERT_EQ(std::lround(samples[frame] * FRAME_NUMBER_SCALE), expected) << "at frame " << frame;
  }
}

/// Situation: the user leaves the screen while a seek waits for a slow network.
/// Current: it stops only after the seek. Covered in JS, which pauses and disconnects instead.
/// Expected: the source stops at once instead of waiting for the seek.
TEST_F(StreamSourceNodeTest, StopDoesNotWaitForAPendingSeek) {
  constexpr size_t READABLE_FRAMES = 1024;
  std::promise<void> connection;
  auto *streamSource = addNumberedStreamSource(30000, {});
  replaceDecoder(
      *streamSource,
      std::make_unique<StallingDecoder>(
          SAMPLE_RATE, READABLE_FRAMES, connection.get_future().share()));
  streamSource->start(0);
  renderUntilHeard(READABLE_FRAMES);

  streamSource->seekToTime(0.25);
  streamSource->stop(0);
  renderQuanta(4);
  const bool stoppedDuringTheSeek = streamSource->isFinished();
  // Before any assertion: the teardown waits for the decoder's thread.
  connection.set_value();

  EXPECT_TRUE(stoppedDuringTheSeek);
}

/// Situation: a stop time falls inside the quantum in which the playback rate holds the source.
/// Expected: it finishes at that time.
TEST_F(StreamSourceNodeTest, StopTimeAppliesAtPlaybackRateZero) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  streamSource->setPlaybackRate(0.0F);
  renderQuanta(1);

  streamSource->stop(1.5 * RENDER_QUANTUM_SIZE / SAMPLE_RATE);
  renderQuanta(1);

  EXPECT_TRUE(streamSource->isFinished());
}

/// Situation: an app still uses a source that was stopped, for example from a late timer.
/// Expected: every command is ignored, and the source stays silent.
TEST_F(StreamSourceNodeTest, StoppedSourceIgnoresEveryCommand) {
  auto *streamSource = addNumberedStreamSource(30000, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  streamSource->stop(0);
  renderUntilEnded(*streamSource);
  ASSERT_TRUE(streamSource->isFinished());
  renderQuanta(1);

  streamSource->setLoop(true);
  streamSource->setPlaybackRate(0.5F);
  streamSource->seekToTime(0);
  streamSource->pause();
  streamSource->start(0);

  EXPECT_TRUE(isSilent(renderQuanta(8)));
  EXPECT_TRUE(streamSource->hasEnded());
}

} // namespace audioapi

// NOLINTEND
