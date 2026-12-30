#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/graph/Graph.h>
#include <audioapi/core/sources/StreamSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/utils/Constants.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/TestWavFile.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// NOLINTBEGIN

namespace audioapi {

/// Plays WAV files whose frame number n (counted from 1) holds the sample n / FRAME_NUMBER_SCALE,
/// so the rendered output shows which frames of the file were played, and in what order.
class StreamSourceNodeTest : public ::testing::Test {
 protected:
  using ControlVertex = graph::ControlGraph::ControlVertex;

  static constexpr int SAMPLE_RATE = 44100;
  static constexpr float FRAME_NUMBER_SCALE = 32768.0F;
  /// Samples a gap in playback can alter: a quantum fading out and one fading in.
  static constexpr size_t FADED_FRAMES = 2 * RENDER_QUANTUM_SIZE;

  std::string path = test::testFilePath("stream-source-node.wav");
  std::shared_ptr<test::MockEventDispatcher> eventDispatcher;
  std::shared_ptr<OfflineAudioContext> context;
  graph::Graph *graph = nullptr;
  ControlVertex *destinationControlNode = nullptr;

  void SetUp() override {
    eventDispatcher = std::make_shared<test::MockEventDispatcher>();
    context =
        std::make_shared<OfflineAudioContext>(2, 60 * SAMPLE_RATE, SAMPLE_RATE, eventDispatcher);
    graph = context->getGraph().get();
    destinationControlNode =
        graph->addNode(std::make_unique<AudioDestinationNode>(context->getSampleRate()));
  }

  void TearDown() override {
    std::remove(path.c_str());
  }

  /// A source for a mono file of @p frameCount numbered frames, wired to the destination.
  StreamSourceNode *addNumberedStreamSource(size_t frameCount, StreamSourceOptions options) {
    std::vector<float> samples(frameCount);
    for (size_t frame = 0; frame < frameCount; ++frame) {
      samples[frame] = static_cast<float>(frame + 1) / FRAME_NUMBER_SCALE;
    }
    return addStreamSource(samples, std::move(options));
  }

  /// A source for a mono file of @p samples, wired to the destination.
  StreamSourceNode *addStreamSource(
      const std::vector<float> &samples,
      StreamSourceOptions options) {
    test::writeFloatWavFile(path, samples, SAMPLE_RATE, 1);

    options.source = decoding::LocalFileSource{.path = path};
    auto *controlNode = graph->addNode(std::make_unique<StreamSourceNode>(context, options));
    EXPECT_TRUE(graph->addEdge(controlNode, destinationControlNode).is_ok());
    return static_cast<StreamSourceNode *>(controlNode->handle->audioNode->asAudioNode());
  }

  /// Renders one quantum and appends the number of every frame heard in it. Silent samples are
  /// skipped: the decoder runs on its own thread, so any quantum may find nothing decoded yet.
  void renderQuantumInto(std::vector<long> &frameNumbers) {
    DSPAudioBuffer out(RENDER_QUANTUM_SIZE, 2, static_cast<float>(SAMPLE_RATE));
    context->processGraph(&out, RENDER_QUANTUM_SIZE);
    for (size_t frame = 0; frame < RENDER_QUANTUM_SIZE; ++frame) {
      const float sample = (*out.getChannel(0))[frame];
      if (sample != 0.0F) {
        frameNumbers.push_back(std::lround(sample * FRAME_NUMBER_SCALE));
      }
    }
  }

  /// Renders @p quantumCount quanta, silence included. Call after waitForDecoder().
  std::vector<float> renderQuanta(size_t quantumCount) {
    std::vector<float> samples;
    DSPAudioBuffer out(RENDER_QUANTUM_SIZE, 2, static_cast<float>(SAMPLE_RATE));
    for (size_t quantum = 0; quantum < quantumCount; ++quantum) {
      context->processGraph(&out, RENDER_QUANTUM_SIZE);
      const auto channel = out.getChannel(0)->span();
      samples.insert(samples.end(), channel.begin(), channel.end());
    }
    return samples;
  }

  /// Waits until the decoder has performed the latest seek and filled at least half the frame
  /// channel, where it may leave it, so that many quanta play without a gap.
  static void waitForDecoder(const StreamSourceNode &streamSource) {
    const auto &daemon = *streamSource.decodingDaemon_;
    const auto isReady = [&] {
      // Before the cursors: until the seek is done they may still count chunks it will drop.
      if (daemon.isSeekPending()) {
        return false;
      }
      const auto queuedChunks =
          daemon.frameSender_.sendCursor() - daemon.frameReader_.frameReceiver_.rcvCursor();
      return queuedChunks >= decoding::FRAME_CHANNEL_CAPACITY / 2 - 1;
    };
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!isReady() && std::chrono::steady_clock::now() < deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(isReady()) << "the decoder did not fill the frame channel";
  }

  /// Renders a quantum without waking the decoder to refill the channel, so that it runs dry.
  std::vector<float> renderQuantumWithoutRefill(StreamSourceNode &streamSource) {
    streamSource.decodingDaemon_->frameReader_.chunksTaken_ = 0;
    return renderQuanta(1);
  }

  static void refill(StreamSourceNode &streamSource) {
    streamSource.decodingDaemon_->wake();
    waitForDecoder(streamSource);
  }

  /// Renders until @p condition holds for the frame numbers heard so far.
  template <typename Condition>
  std::vector<long> renderUntil(Condition condition) {
    std::vector<long> frameNumbers;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!condition(frameNumbers) && std::chrono::steady_clock::now() < deadline) {
      const size_t heardBefore = frameNumbers.size();
      renderQuantumInto(frameNumbers);
      if (frameNumbers.size() == heardBefore) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    }
    return frameNumbers;
  }

  std::vector<long> renderUntilHeard(size_t frameCount) {
    return renderUntil([frameCount](const std::vector<long> &frameNumbers) {
      return frameNumbers.size() >= frameCount;
    });
  }

  std::vector<long> renderUntilFinished(const StreamSourceNode &streamSource) {
    return renderUntil([&](const std::vector<long> &) { return streamSource.isFinished(); });
  }

  static bool holdsDecoder(const StreamSourceNode &streamSource) {
    return streamSource.decodingDaemon_ != nullptr;
  }

  static bool isDrainingTail(const StreamSourceNode &streamSource) {
    return streamSource.decodingDaemon_ != nullptr &&
        streamSource.decodingDaemon_->frameReader_.hasEnded() && !streamSource.isFinished();
  }

  static void reportStall(StreamSourceNode &streamSource) {
    streamSource.bufferingStateDispatcher_.advance(/* hasData */ false, SAMPLE_RATE);
  }
};

TEST_F(StreamSourceNodeTest, PlaysEveryFrameOfTheFileOnceAndInOrder) {
  constexpr size_t FILE_FRAMES = 1000;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);

  const auto heard = renderUntilFinished(*streamSource);

  ASSERT_TRUE(streamSource->isFinished());
  ASSERT_EQ(heard.size(), FILE_FRAMES);
  for (size_t frame = 0; frame < FILE_FRAMES; ++frame) {
    ASSERT_EQ(heard[frame], static_cast<long>(frame + 1)) << "at output frame " << frame;
  }
}

/// The file is not a whole number of quanta long, so restarts arrive part-way through one. At rate
/// 1 the output is a copy of the file.
TEST_F(StreamSourceNodeTest, LoopRestartFollowsTheLastFrameWithoutAGap) {
  constexpr size_t FILE_FRAMES = 300;
  constexpr size_t QUANTA = 20;
  for (const bool preservesPitch : {true, false}) {
    SCOPED_TRACE(preservesPitch ? "pitch kept" : "pitch follows the rate");
    StreamSourceOptions options;
    options.loop = true;
    options.preservesPitch = preservesPitch;
    auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
    waitForDecoder(*streamSource);
    streamSource->start(0);

    // The channel holds only a few rounds of so short a file, and this renders faster than real time.
    std::vector<float> samples;
    for (size_t quantum = 0; quantum < QUANTA; ++quantum) {
      const auto rendered = renderQuanta(1);
      samples.insert(samples.end(), rendered.begin(), rendered.end());
      refill(*streamSource);
    }

    for (size_t frame = 0; frame < samples.size(); ++frame) {
      ASSERT_EQ(
          std::lround(samples[frame] * FRAME_NUMBER_SCALE),
          static_cast<long>(frame % FILE_FRAMES + 1))
          << "at output frame " << frame;
    }
    EXPECT_NEAR(streamSource->getCurrentTime() * SAMPLE_RATE, samples.size() % FILE_FRAMES, 1.0);
    streamSource->stop(0);
    renderUntilFinished(*streamSource);
  }
}

/// A stretcher reset at the restart would fade the constant signal in again.
TEST_F(StreamSourceNodeTest, LoopRestartDoesNotResetTheStretcher) {
  constexpr size_t FILE_FRAMES = 3000;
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

/// The stretcher reads the restart about 50 ms before it is heard.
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

/// Shorter than the stretcher's warm-up, so it restarts again before a restart is heard.
TEST_F(StreamSourceNodeTest, PositionStaysBoundedWhenAVeryShortFileLoops) {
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

/// A constant signal, so silence or a fade at the start shows.
TEST_F(StreamSourceNodeTest, StartsAtFullLevelAtAnyRate) {
  constexpr float LEVEL = 0.5F;
  for (const bool preservesPitch : {true, false}) {
    for (const float rate : {0.5F, 0.7F, 1.0F, 1.5F, 4.0F}) {
      SCOPED_TRACE(::testing::Message() << "rate " << rate << ", pitch kept " << preservesPitch);
      StreamSourceOptions options;
      options.playbackRate = rate;
      options.preservesPitch = preservesPitch;
      auto *streamSource = addStreamSource(std::vector<float>(SAMPLE_RATE, LEVEL), options);
      waitForDecoder(*streamSource);
      streamSource->start(0);

      // The fastest one needs more than the decoder has ready, so it can take a moment.
      renderUntil([](const std::vector<long> &heard) { return !heard.empty(); });
      waitForDecoder(*streamSource);
      for (const float sample : renderQuanta(4)) {
        ASSERT_NEAR(sample, LEVEL, 1e-4F);
      }
      streamSource->stop(0);
      renderUntilFinished(*streamSource);
    }
  }
}

TEST_F(StreamSourceNodeTest, FirstQuantumAtAnotherRateIsNotSilent) {
  constexpr float LEVEL = 0.5F;
  for (const float rate : {0.5F, 0.7F, 1.5F}) {
    StreamSourceOptions options;
    options.playbackRate = rate;
    auto *streamSource = addStreamSource(std::vector<float>(SAMPLE_RATE, LEVEL), options);
    waitForDecoder(*streamSource);
    streamSource->start(0);
    for (const float sample : renderQuanta(1)) {
      ASSERT_NEAR(sample, LEVEL, 1e-4F) << "at rate " << rate;
    }
    streamSource->stop(0);
    renderUntilFinished(*streamSource);
  }
}

/// Every update costs a JS call and usually a render.
TEST_F(StreamSourceNodeTest, PositionUpdatesAreAsFrequentAtAnyRate) {
  constexpr size_t QUANTA = 2 * SAMPLE_RATE / RENDER_QUANTUM_SIZE;
  for (const float rate : {0.5F, 1.0F, 4.0F}) {
    int updates = 0;
    ON_CALL(
        *eventDispatcher,
        dispatchEventFromAudioThread(::testing::_, AudioEvent::POSITION_CHANGED, 1, ::testing::_))
        .WillByDefault([&updates](auto &&...) {
          ++updates;
          return true;
        });
    StreamSourceOptions options;
    options.playbackRate = rate;
    auto *streamSource = addStreamSource(std::vector<float>(9 * SAMPLE_RATE, 0.5F), options);
    streamSource->assignOnPositionChangedCallbackId(1);
    streamSource->start(0);

    // Two seconds, in pieces the decoder can keep up with.
    for (size_t quantum = 0; quantum < QUANTA; quantum += 8) {
      waitForDecoder(*streamSource);
      renderQuanta(8);
    }

    EXPECT_NEAR(updates, 2.0 / ON_POSITION_CHANGED_INTERVAL, 1.0) << "at rate " << rate;
    streamSource->stop(0);
    renderUntilFinished(*streamSource);
  }
}

/// The frame that is heard has to be the one the position tells, whatever the rate was before.
TEST_F(StreamSourceNodeTest, RateChangesSkipNothingAndKeepThePosition) {
  struct Change {
    float rate;
    bool preservesPitch;
  };
  StreamSourceOptions options;
  auto *streamSource = addNumberedStreamSource(8 * SAMPLE_RATE, options);
  waitForDecoder(*streamSource);
  streamSource->start(0);

  for (const auto [rate, preservesPitch] :
       {Change{1.0F, true},
        {1.5F, true},
        {1.0F, true},
        {0.7F, true},
        {1.0F, true},
        {1.5F, true},
        {1.5F, false},
        {1.5F, true},
        {0.6F, false},
        {1.0F, false},
        {1.0F, true}}) {
    SCOPED_TRACE(::testing::Message() << "rate " << rate << ", pitch kept " << preservesPitch);
    streamSource->setPlaybackRate(rate);
    streamSource->setPreservesPitch(preservesPitch);
    // Half a search window, a crossfade, and what a hop at the original speed is behind.
    const double tolerance = (0.02 + 0.01 * std::max(rate, 1.0F)) * SAMPLE_RATE;
    for (int quantum = 0; quantum < 60; ++quantum) {
      waitForDecoder(*streamSource);
      const float heard = renderQuanta(1).back() * FRAME_NUMBER_SCALE;
      ASSERT_NEAR(heard, streamSource->getCurrentTime() * SAMPLE_RATE, tolerance)
          << "after quantum " << quantum;
    }
  }
}

/// A steady tone, so silence, a jump or a restarted stretcher shows as a step.
TEST_F(StreamSourceNodeTest, RateAndPitchChangesDoNotClick) {
  constexpr float FREQUENCY = 440.0F;
  std::vector<float> tone(8 * SAMPLE_RATE);
  for (size_t i = 0; i < tone.size(); ++i) {
    tone[i] =
        static_cast<float>(std::sin(2.0 * M_PI * FREQUENCY * static_cast<double>(i) / SAMPLE_RATE));
  }
  auto *streamSource = addStreamSource(tone, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  float previous = 0.0F;
  size_t silentRun = 0;
  for (const float rate : {1.0F, 1.5F, 1.0F, 0.7F, 2.0F, 1.0F, 1.2F}) {
    for (const bool preservesPitch : {true, false}) {
      SCOPED_TRACE(::testing::Message() << "rate " << rate << ", pitch kept " << preservesPitch);
      streamSource->setPlaybackRate(rate);
      streamSource->setPreservesPitch(preservesPitch);
      const float highest = FREQUENCY * std::max(2.0F, rate);
      for (int quantum = 0; quantum < 30; ++quantum) {
        waitForDecoder(*streamSource);
        for (const float sample : renderQuanta(1)) {
          ASSERT_LE(std::abs(sample - previous), 1.1F * 2.0F * PI * highest / SAMPLE_RATE);
          silentRun = std::abs(sample) < 1e-3F ? silentRun + 1 : 0;
          ASSERT_LE(silentRun, 4U);
          previous = sample;
        }
      }
    }
  }
}

TEST_F(StreamSourceNodeTest, SeekAtAnotherRatePlaysFromTheTarget) {
  constexpr double TARGET_FRAME = 3.0 * SAMPLE_RATE;
  StreamSourceOptions options;
  options.playbackRate = 1.5F;
  auto *streamSource = addNumberedStreamSource(5 * SAMPLE_RATE, options);
  waitForDecoder(*streamSource);
  streamSource->start(0);
  renderQuanta(20);

  streamSource->seekToTime(TARGET_FRAME / SAMPLE_RATE);
  waitForDecoder(*streamSource);

  // At once, as far as the ramp from the audio before the seek allows.
  const float heard = renderQuanta(1).back() * FRAME_NUMBER_SCALE;
  EXPECT_NEAR(heard, TARGET_FRAME + RENDER_QUANTUM_SIZE, RENDER_QUANTUM_SIZE);
  EXPECT_NEAR(
      streamSource->getCurrentTime() * SAMPLE_RATE, TARGET_FRAME + 1.5 * RENDER_QUANTUM_SIZE, 0.01);
}

TEST_F(StreamSourceNodeTest, StartsAndStopsOnTheExactFrame) {
  constexpr size_t START_FRAME = 1000;
  constexpr size_t STOP_FRAME = 5000;
  for (const float rate : {1.0F, 1.5F}) {
    SCOPED_TRACE(rate);
    StreamSourceOptions options;
    options.playbackRate = rate;
    auto *streamSource = addStreamSource(std::vector<float>(SAMPLE_RATE, 0.5F), options);
    waitForDecoder(*streamSource);
    const auto now = static_cast<double>(context->getCurrentTime());
    // Half a frame later, so that rounding cannot move it.
    streamSource->start(now + (START_FRAME + 0.25) / SAMPLE_RATE);
    streamSource->stop(now + (STOP_FRAME + 0.25) / SAMPLE_RATE);

    std::vector<float> samples;
    while (samples.size() < STOP_FRAME + 2 * RENDER_QUANTUM_SIZE) {
      const auto quantum = renderQuanta(1);
      samples.insert(samples.end(), quantum.begin(), quantum.end());
      if (!streamSource->isFinished()) {
        waitForDecoder(*streamSource);
      }
    }
    for (size_t frame = 0; frame < samples.size(); ++frame) {
      const bool isPlaying = frame >= START_FRAME && frame < STOP_FRAME;
      ASSERT_NEAR(samples[frame], isPlaying ? 0.5F : 0.0F, 1e-4F) << "at frame " << frame;
    }
  }
}

/// Playback goes on where it stopped.
TEST_F(StreamSourceNodeTest, RunningDrySkipsNothing) {
  constexpr size_t FILE_FRAMES = 200000;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);

  long lastFrame = 0;
  size_t gaps = 0;
  while (true) {
    // The last sample is past any fade.
    const long frame =
        std::lround(renderQuantumWithoutRefill(*streamSource).back() * FRAME_NUMBER_SCALE);
    if (streamSource->isFinished()) {
      break;
    }
    if (frame == 0) {
      ++gaps;
      refill(*streamSource);
      continue;
    }
    ASSERT_GT(frame, lastFrame);
    ASSERT_LE(frame, lastFrame + static_cast<long>(RENDER_QUANTUM_SIZE)) << "skipped";
    ASSERT_NEAR(streamSource->getCurrentTime() * SAMPLE_RATE, frame, 0.01);
    lastFrame = frame;
  }

  EXPECT_GT(gaps, 1U);
  EXPECT_GE(lastFrame, static_cast<long>(FILE_FRAMES - RENDER_QUANTUM_SIZE));
}

TEST_F(StreamSourceNodeTest, SeekContinuesFromTheTargetFrame) {
  constexpr size_t FILE_FRAMES = 30000;
  constexpr long TARGET_FRAME = SAMPLE_RATE / 4;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, {});
  waitForDecoder(*streamSource);
  streamSource->start(0);
  ASSERT_GE(renderUntilHeard(300).size(), 300U);

  streamSource->seekToTime(static_cast<double>(TARGET_FRAME) / SAMPLE_RATE);
  waitForDecoder(*streamSource);
  const auto heard = renderUntilHeard(1000);

  ASSERT_GE(heard.size(), 1000U);
  for (size_t frame = FADED_FRAMES + 1; frame < heard.size(); ++frame) {
    ASSERT_EQ(heard[frame], heard[frame - 1] + 1) << "at frame " << frame << " after the seek";
  }
  // Every frame from the target on was played; what else was heard is the fade out before it.
  const auto framesPlayed = heard.back() - TARGET_FRAME;
  EXPECT_LE(framesPlayed, static_cast<long>(heard.size()));
  EXPECT_GE(framesPlayed, static_cast<long>(heard.size() - RENDER_QUANTUM_SIZE));
}

/// At rate 0.5 a quantum reads half a decoder chunk, so a seek lands with part of a chunk unread.
/// The resampled output steps by at most one frame number per sample while playback is continuous.
TEST_F(StreamSourceNodeTest, RejectedSeekContinuesFromThePlayingPosition) {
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

/// The stretcher holds audio from before the seek, which must not be drained as the file's tail.
TEST_F(StreamSourceNodeTest, SeekToTheEndDropsTheAudioHeldFromBeforeIt) {
  for (const bool preservesPitch : {true, false}) {
    SCOPED_TRACE(preservesPitch ? "pitch kept" : "pitch follows the rate");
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
    EXPECT_TRUE(renderUntilFinished(*streamSource).empty());
    EXPECT_TRUE(streamSource->isFinished());
  }
}

/// A constant signal, so any step steeper than a fade over one quantum is a click.
TEST_F(StreamSourceNodeTest, GapsInPlaybackDoNotClick) {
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

  // Unlike other sources, it still has a fade to play while it waits for its start time.
  streamSource->pause();
  streamSource->start(
      context->getCurrentTime() + 4.0 * RENDER_QUANTUM_SIZE / static_cast<double>(SAMPLE_RATE));
  expectNoClick("waiting to resume", 12);
  ASSERT_TRUE(streamSource->isPlaying());

  size_t quanta = 0;
  while (previous != 0.0F) {
    ASSERT_LT(++quanta, 10000U);
    for (const float sample : renderQuantumWithoutRefill(*streamSource)) {
      ASSERT_LE(std::abs(sample - previous), 1.01F * FADE_STEP) << "decoder running dry";
      previous = sample;
    }
  }
  refill(*streamSource);
  expectNoClick("decoder back", 8);
  EXPECT_EQ(previous, LEVEL);
}

/// The first quantum already reads the whole file.
TEST_F(StreamSourceNodeTest, FrameLeftInTheStretcherIsPlayedAtTheEnd) {
  constexpr size_t FILE_FRAMES = RENDER_QUANTUM_SIZE + 1;
  StreamSourceOptions options;
  options.preservesPitch = false;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  streamSource->start(0);

  const auto heard = renderUntilFinished(*streamSource);

  ASSERT_TRUE(streamSource->isFinished());
  EXPECT_EQ(std::ranges::max(heard), static_cast<long>(FILE_FRAMES));
}

/// The stretcher only takes rates up to the maximum.
TEST_F(StreamSourceNodeTest, InitialRateAboveTheMaximumIsIgnored) {
  constexpr size_t FILE_FRAMES = 1000;
  StreamSourceOptions options;
  options.playbackRate = 100.0F;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  waitForDecoder(*streamSource);
  streamSource->start(0);

  EXPECT_EQ(renderUntilFinished(*streamSource).size(), FILE_FRAMES) << "not played at rate 1";
}

/// Shorter than the stretcher's search window.
TEST_F(StreamSourceNodeTest, ShortClipIsHeardAtANearUnitRate) {
  constexpr size_t FILE_FRAMES = 1024;
  StreamSourceOptions options;
  options.playbackRate = 1.005F;
  auto *streamSource = addNumberedStreamSource(FILE_FRAMES, options);
  streamSource->start(0);

  const auto heard = renderUntilFinished(*streamSource);

  ASSERT_TRUE(streamSource->isFinished());
  ASSERT_FALSE(heard.empty());
  EXPECT_GE(heard.size(), static_cast<size_t>(FILE_FRAMES / options.playbackRate));
  EXPECT_NEAR(std::ranges::max(heard), static_cast<long>(FILE_FRAMES), 1);
}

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
  ASSERT_FALSE(streamSource->isFinished());
  EXPECT_LE(heardWhileHeld.size(), static_cast<size_t>(RENDER_QUANTUM_SIZE)) << "only the fade";

  streamSource->setPlaybackRate(0.5F);
  const auto tail = renderUntilFinished(*streamSource);
  EXPECT_TRUE(streamSource->isFinished());
  EXPECT_GT(tail.size(), static_cast<size_t>(2 * RENDER_QUANTUM_SIZE)) << "more than a fade";
}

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
  ASSERT_FALSE(streamSource->isFinished());
  EXPECT_LE(heardWhilePaused.size(), static_cast<size_t>(RENDER_QUANTUM_SIZE)) << "only the fade";

  streamSource->start(0);
  const auto tail = renderUntilFinished(*streamSource);
  EXPECT_TRUE(streamSource->isFinished());
  EXPECT_GT(tail.size(), static_cast<size_t>(2 * RENDER_QUANTUM_SIZE)) << "more than a fade";
}

TEST_F(StreamSourceNodeTest, StopTakesEffectWhileRateZeroHoldsTheTail) {
  StreamSourceOptions options;
  options.playbackRate = 0.5F;
  auto *streamSource = addNumberedStreamSource(4000, options);
  streamSource->start(0);
  renderUntil([&](const std::vector<long> &) { return isDrainingTail(*streamSource); });
  ASSERT_TRUE(isDrainingTail(*streamSource));

  streamSource->setPlaybackRate(0.0F);
  streamSource->stop(0);
  renderUntilFinished(*streamSource);

  EXPECT_TRUE(streamSource->isFinished());
}

TEST_F(StreamSourceNodeTest, RateZeroEndsAReportedStall) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->assignOnBufferingStateChangeCallbackId(1);
  reportStall(*streamSource);
  ASSERT_TRUE(streamSource->isBuffering());

  streamSource->setPlaybackRate(0.0F);

  EXPECT_FALSE(streamSource->isBuffering());
}

TEST_F(StreamSourceNodeTest, StoppingReleasesTheDecoder) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->start(0);
  streamSource->stop(0);
  ASSERT_TRUE(holdsDecoder(*streamSource));

  renderUntilFinished(*streamSource);

  ASSERT_TRUE(streamSource->isFinished());
  EXPECT_FALSE(holdsDecoder(*streamSource));
}

TEST_F(StreamSourceNodeTest, StoppingDuringPlaybackOrPauseReleasesTheDecoder) {
  for (const bool isPaused : {false, true}) {
    SCOPED_TRACE(isPaused ? "paused" : "playing");
    auto *streamSource = addNumberedStreamSource(30000, {});
    waitForDecoder(*streamSource);
    streamSource->start(0);
    renderQuanta(4);
    ASSERT_TRUE(streamSource->isPlaying());
    if (isPaused) {
      streamSource->pause();
      renderQuanta(1);
    }

    streamSource->stop(0);
    renderQuanta(1);

    ASSERT_TRUE(streamSource->isFinished());
    EXPECT_FALSE(holdsDecoder(*streamSource));
  }
}

/// The node lives until JS garbage-collects it, so a source that played to the end must not keep
/// its decoder and frame channel until then.
TEST_F(StreamSourceNodeTest, PlayingToTheEndReleasesTheDecoder) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->start(0);

  renderUntilFinished(*streamSource);

  ASSERT_TRUE(streamSource->isFinished());
  EXPECT_FALSE(holdsDecoder(*streamSource));
}

/// Destroying the decoder joins its thread, so a full disposal queue must not make the audio
/// thread do it.
TEST_F(StreamSourceNodeTest, FinishedSourceKeepsTheDecoderUntilTheDisposerHasRoom) {
  struct BlocksDisposer {
    std::promise<void> &entered;
    std::future<void> released;
    ~BlocksDisposer() {
      entered.set_value();
      released.wait();
    }
  };

  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->start(0);
  std::vector<long> heard;
  renderQuantumInto(heard);

  auto *disposer = context->getDisposer();
  std::promise<void> entered;
  std::promise<void> release;
  disposer->dispose(
      std::unique_ptr<BlocksDisposer>(new BlocksDisposer{entered, release.get_future()}));
  entered.get_future().wait();
  while (disposer->dispose(std::make_unique<int>(0))) {}

  renderUntilFinished(*streamSource);
  const bool finishedWhileFull = streamSource->isFinished();
  for (int quantum = 0; quantum < 4; ++quantum) {
    renderQuantumInto(heard);
  }
  const bool keptWhileFull = holdsDecoder(*streamSource);
  // Before any assertion: the context's teardown waits for the disposer's thread.
  release.set_value();

  EXPECT_TRUE(finishedWhileFull);
  EXPECT_TRUE(keptWhileFull);
  renderUntil([&](const std::vector<long> &) { return !holdsDecoder(*streamSource); });
  EXPECT_FALSE(holdsDecoder(*streamSource));
}

TEST_F(StreamSourceNodeTest, ControlsAfterTheEndRenderSilence) {
  auto *streamSource = addNumberedStreamSource(1000, {});
  streamSource->start(0);
  renderUntilFinished(*streamSource);
  ASSERT_TRUE(streamSource->isFinished());

  streamSource->setLoop(true);
  streamSource->seekToTime(0);
  streamSource->setPlaybackRate(0.5F);
  streamSource->start(0);
  std::vector<long> heard;
  for (int quantum = 0; quantum < 4; ++quantum) {
    renderQuantumInto(heard);
  }

  EXPECT_TRUE(heard.empty());
}

} // namespace audioapi

// NOLINTEND
