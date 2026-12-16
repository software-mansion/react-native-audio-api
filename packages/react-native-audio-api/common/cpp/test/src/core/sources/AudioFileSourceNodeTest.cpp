#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/sources/AudioFileSourceNode.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/graph/Graph.h>
#include <audioapi/types/NodeOptions.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <gtest/gtest.h>
#include <test/src/MockAudioEventHandlerRegistry.h>
#include <test/src/utils/TestWavFile.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// NOLINTBEGIN

namespace audioapi {

/// Plays WAV files whose frame number n (counted from 1) holds the sample n / FRAME_NUMBER_SCALE,
/// so the rendered output shows which frames of the file were played, and in what order.
class AudioFileSourceNodeTest : public ::testing::Test {
 protected:
  using HostVertex = utils::graph::HostGraph::HostVertex;

  static constexpr int SAMPLE_RATE = 44100;
  static constexpr float FRAME_NUMBER_SCALE = 32768.0F;

  std::string path = test::testFilePath("audio-file-source-node.wav");
  std::shared_ptr<MockAudioEventHandlerRegistry> eventRegistry;
  std::shared_ptr<OfflineAudioContext> context;
  utils::graph::Graph *graph = nullptr;
  HostVertex *destinationHostNode = nullptr;

  void SetUp() override {
    eventRegistry = std::make_shared<MockAudioEventHandlerRegistry>();
    context =
        std::make_shared<OfflineAudioContext>(2, 60 * SAMPLE_RATE, SAMPLE_RATE, eventRegistry);
    graph = context->getGraph().get();
    destinationHostNode =
        graph->addNode(std::make_unique<AudioDestinationNode>(context->getSampleRate()));
  }

  void TearDown() override {
    std::remove(path.c_str());
  }

  /// A source for a mono file of @p frameCount numbered frames, wired to the destination.
  AudioFileSourceNode *addNumberedFileSource(size_t frameCount, AudioFileSourceOptions options) {
    std::vector<float> samples(frameCount);
    for (size_t frame = 0; frame < frameCount; ++frame) {
      samples[frame] = static_cast<float>(frame + 1) / FRAME_NUMBER_SCALE;
    }
    test::writeFloatWavFile(path, samples, SAMPLE_RATE, 1);

    options.source = decoding::LocalFileSource{.path = path};
    auto *hostNode = graph->addNode(std::make_unique<AudioFileSourceNode>(context, options));
    EXPECT_TRUE(graph->addEdge(hostNode, destinationHostNode).is_ok());
    return static_cast<AudioFileSourceNode *>(hostNode->handle->audioNode->asAudioNode());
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

  std::vector<long> renderUntilFinished(const AudioFileSourceNode &fileSource) {
    return renderUntil([&](const std::vector<long> &) { return fileSource.isFinished(); });
  }

  static bool holdsDecoder(const AudioFileSourceNode &fileSource) {
    return fileSource.seekDecoderDaemon_ != nullptr;
  }

  static bool isDrainingTail(const AudioFileSourceNode &fileSource) {
    return fileSource.endOfStreamPhase_ == AudioFileSourceNode::EndOfStreamPhase::Draining;
  }

  static void reportStall(AudioFileSourceNode &fileSource) {
    fileSource.bufferingStateDispatcher_.advance(/* hasData */ false, SAMPLE_RATE);
  }
};

TEST_F(AudioFileSourceNodeTest, PlaysEveryFrameOfTheFileOnceAndInOrder) {
  constexpr size_t FILE_FRAMES = 1000;
  auto *fileSource = addNumberedFileSource(FILE_FRAMES, {});
  fileSource->start(0);

  const auto heard = renderUntilFinished(*fileSource);

  ASSERT_TRUE(fileSource->isFinished());
  ASSERT_EQ(heard.size(), FILE_FRAMES);
  for (size_t frame = 0; frame < FILE_FRAMES; ++frame) {
    ASSERT_EQ(heard[frame], static_cast<long>(frame + 1)) << "at output frame " << frame;
  }
}

/// At rate 1 without pitch preservation the resampler reproduces its input, and the file is not
/// a whole number of decoder chunks long, so the restart arrives part-way through a quantum.
TEST_F(AudioFileSourceNodeTest, LoopRestartPlaysTheFileFromItsFirstFrame) {
  constexpr size_t FILE_FRAMES = 300;
  AudioFileSourceOptions options;
  options.loop = true;
  options.preservesPitch = false;
  auto *fileSource = addNumberedFileSource(FILE_FRAMES, options);
  fileSource->start(0);

  const auto heard = renderUntilHeard(4 * FILE_FRAMES);

  // The resampler holds its last frame while it waits for the restart; fold those repeats.
  std::vector<long> played;
  for (const long frameNumber : heard) {
    if (played.empty() || played.back() != frameNumber) {
      played.push_back(frameNumber);
    }
  }
  // The first pass fades in from silence, which alters its samples; check the passes after it.
  size_t restart = 1;
  while (restart < played.size() && played[restart] > played[restart - 1]) {
    ++restart;
  }
  ASSERT_GE(played.size(), restart + 2 * FILE_FRAMES);
  for (size_t frame = 0; frame < 2 * FILE_FRAMES; ++frame) {
    ASSERT_EQ(played[restart + frame], static_cast<long>(frame % FILE_FRAMES + 1))
        << "at frame " << frame << " after the first restart";
  }
}

TEST_F(AudioFileSourceNodeTest, SeekContinuesFromTheTargetFrame) {
  constexpr size_t FILE_FRAMES = 30000;
  constexpr long TARGET_FRAME = SAMPLE_RATE / 4;
  auto *fileSource = addNumberedFileSource(FILE_FRAMES, {});
  fileSource->start(0);
  ASSERT_GE(renderUntilHeard(300).size(), 300U);

  fileSource->seekToTime(static_cast<double>(TARGET_FRAME) / SAMPLE_RATE);
  const auto heard = renderUntilHeard(1000);

  ASSERT_GE(heard.size(), 1000U);
  for (size_t frame = 0; frame < 1000; ++frame) {
    ASSERT_EQ(heard[frame], TARGET_FRAME + 1 + static_cast<long>(frame))
        << "at frame " << frame << " after the seek";
  }
}

/// At rate 0.5 a quantum reads half a decoder chunk, so a seek lands with part of a chunk unread.
/// The resampled output steps by at most one frame number per sample while playback is continuous.
TEST_F(AudioFileSourceNodeTest, RejectedSeekContinuesFromThePlayingPosition) {
  constexpr size_t FILE_FRAMES = 30000;
  AudioFileSourceOptions options;
  options.preservesPitch = false;
  options.playbackRate = 0.5F;
  auto *fileSource = addNumberedFileSource(FILE_FRAMES, options);
  fileSource->start(0);
  const auto heardBefore = renderUntilHeard(300);
  ASSERT_GE(heardBefore.size(), 300U);

  // Every decoder backend rejects a seek to a non-finite time.
  fileSource->seekToTime(std::nan(""));
  auto heard = renderUntilHeard(1000);

  ASSERT_GE(heard.size(), 1000U);
  heard.insert(heard.begin(), heardBefore.back());
  for (size_t frame = 1; frame < heard.size(); ++frame) {
    const long step = heard[frame] - heard[frame - 1];
    ASSERT_TRUE(step == 0 || step == 1)
        << "jumped from " << heard[frame - 1] << " to " << heard[frame] << " at frame " << frame;
  }
}

TEST_F(AudioFileSourceNodeTest, SeekAtPlaybackRateZeroMovesTheHeldPlayhead) {
  constexpr size_t FILE_FRAMES = 30000;
  constexpr double TARGET_TIME = 0.25;
  auto *fileSource = addNumberedFileSource(FILE_FRAMES, {});
  fileSource->start(0);
  ASSERT_GE(renderUntilHeard(300).size(), 300U);

  fileSource->setPlaybackRate(0.0F);
  fileSource->seekToTime(TARGET_TIME);
  renderUntil(
      [&](const std::vector<long> &) { return fileSource->getCurrentTime() == TARGET_TIME; });

  EXPECT_EQ(fileSource->getCurrentTime(), TARGET_TIME);
}

/// The resampler reads one frame ahead, so the first quantum takes all 129 frames and plays 128.
TEST_F(AudioFileSourceNodeTest, ResamplerPlaysItsPendingFrameAtTheEnd) {
  constexpr size_t FILE_FRAMES = RENDER_QUANTUM_SIZE + 1;
  AudioFileSourceOptions options;
  options.preservesPitch = false;
  auto *fileSource = addNumberedFileSource(FILE_FRAMES, options);
  fileSource->start(0);

  const auto heard = renderUntilFinished(*fileSource);

  ASSERT_TRUE(fileSource->isFinished());
  EXPECT_EQ(std::ranges::max(heard), static_cast<long>(FILE_FRAMES));
}

/// Shorter than the stretcher's search window.
TEST_F(AudioFileSourceNodeTest, ShortClipIsHeardAtANearUnitRate) {
  constexpr size_t FILE_FRAMES = 1024;
  AudioFileSourceOptions options;
  options.playbackRate = 1.005F;
  auto *fileSource = addNumberedFileSource(FILE_FRAMES, options);
  fileSource->start(0);

  const auto heard = renderUntilFinished(*fileSource);

  ASSERT_TRUE(fileSource->isFinished());
  ASSERT_FALSE(heard.empty());
  EXPECT_GE(heard.size(), static_cast<size_t>(FILE_FRAMES / options.playbackRate));
  EXPECT_NEAR(std::ranges::max(heard), static_cast<long>(FILE_FRAMES), 1);
}

TEST_F(AudioFileSourceNodeTest, RateZeroHoldsTheTailUntilTheRateIsNonzero) {
  AudioFileSourceOptions options;
  options.playbackRate = 0.5F;
  auto *fileSource = addNumberedFileSource(4000, options);
  fileSource->start(0);
  renderUntil([&](const std::vector<long> &) { return isDrainingTail(*fileSource); });
  ASSERT_TRUE(isDrainingTail(*fileSource));

  fileSource->setPlaybackRate(0.0F);
  std::vector<long> heardWhileHeld;
  for (int quantum = 0; quantum < 8; ++quantum) {
    renderQuantumInto(heardWhileHeld);
  }
  ASSERT_FALSE(fileSource->isFinished());
  EXPECT_LE(heardWhileHeld.size(), static_cast<size_t>(RENDER_QUANTUM_SIZE)) << "only the fade";

  fileSource->setPlaybackRate(0.5F);
  const auto tail = renderUntilFinished(*fileSource);
  EXPECT_TRUE(fileSource->isFinished());
  EXPECT_GT(tail.size(), static_cast<size_t>(2 * RENDER_QUANTUM_SIZE)) << "more than a fade";
}

TEST_F(AudioFileSourceNodeTest, StopTakesEffectWhileRateZeroHoldsTheTail) {
  AudioFileSourceOptions options;
  options.playbackRate = 0.5F;
  auto *fileSource = addNumberedFileSource(4000, options);
  fileSource->start(0);
  renderUntil([&](const std::vector<long> &) { return isDrainingTail(*fileSource); });
  ASSERT_TRUE(isDrainingTail(*fileSource));

  fileSource->setPlaybackRate(0.0F);
  fileSource->stop(0);
  renderUntilFinished(*fileSource);

  EXPECT_TRUE(fileSource->isFinished());
}

TEST_F(AudioFileSourceNodeTest, RateZeroEndsAReportedStall) {
  auto *fileSource = addNumberedFileSource(1000, {});
  fileSource->assignOnBufferingStateChangeCallbackId(1);
  reportStall(*fileSource);
  ASSERT_TRUE(fileSource->isBuffering());

  fileSource->setPlaybackRate(0.0F);

  EXPECT_FALSE(fileSource->isBuffering());
}

TEST_F(AudioFileSourceNodeTest, StoppingReleasesTheDecoder) {
  auto *fileSource = addNumberedFileSource(1000, {});
  fileSource->start(0);
  fileSource->stop(0);
  ASSERT_TRUE(holdsDecoder(*fileSource));

  renderUntilFinished(*fileSource);

  ASSERT_TRUE(fileSource->isFinished());
  EXPECT_FALSE(holdsDecoder(*fileSource));
}

/// The node lives until JS garbage-collects it, so a source that played to the end must not keep
/// its decoder and frame channel until then.
TEST_F(AudioFileSourceNodeTest, PlayingToTheEndReleasesTheDecoder) {
  auto *fileSource = addNumberedFileSource(1000, {});
  fileSource->start(0);

  renderUntilFinished(*fileSource);

  ASSERT_TRUE(fileSource->isFinished());
  EXPECT_FALSE(holdsDecoder(*fileSource));
}

/// Destroying the decoder joins its thread, so a full disposal queue must not make the audio
/// thread do it.
TEST_F(AudioFileSourceNodeTest, FinishedSourceKeepsTheDecoderUntilTheDisposerHasRoom) {
  struct BlocksDisposer {
    std::promise<void> &entered;
    std::future<void> released;
    ~BlocksDisposer() {
      entered.set_value();
      released.wait();
    }
  };

  auto *fileSource = addNumberedFileSource(1000, {});
  fileSource->start(0);
  std::vector<long> heard;
  renderQuantumInto(heard);

  auto *disposer = context->getDisposer();
  std::promise<void> entered;
  std::promise<void> release;
  disposer->dispose(
      std::unique_ptr<BlocksDisposer>(new BlocksDisposer{entered, release.get_future()}));
  entered.get_future().wait();
  while (disposer->dispose(std::make_unique<int>(0))) {}

  renderUntilFinished(*fileSource);
  const bool finishedWhileFull = fileSource->isFinished();
  for (int quantum = 0; quantum < 4; ++quantum) {
    renderQuantumInto(heard);
  }
  const bool keptWhileFull = holdsDecoder(*fileSource);
  // Before any assertion: the context's teardown waits for the disposer's thread.
  release.set_value();

  EXPECT_TRUE(finishedWhileFull);
  EXPECT_TRUE(keptWhileFull);
  renderUntil([&](const std::vector<long> &) { return !holdsDecoder(*fileSource); });
  EXPECT_FALSE(holdsDecoder(*fileSource));
}

TEST_F(AudioFileSourceNodeTest, ControlsAfterTheEndRenderSilence) {
  auto *fileSource = addNumberedFileSource(1000, {});
  fileSource->start(0);
  renderUntilFinished(*fileSource);
  ASSERT_TRUE(fileSource->isFinished());

  fileSource->setLoop(true);
  fileSource->seekToTime(0);
  fileSource->setPlaybackRate(0.5F);
  fileSource->start(0);
  std::vector<long> heard;
  for (int quantum = 0; quantum < 4; ++quantum) {
    renderQuantumInto(heard);
  }

  EXPECT_TRUE(heard.empty());
}

} // namespace audioapi

// NOLINTEND
