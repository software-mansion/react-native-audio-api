#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/graph/Graph.h>
#include <audioapi/core/sources/StreamSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/utils/Constants.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/TestWavFile.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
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
  /// The graph's side of the source added last.
  ControlVertex *streamSourceControlNode = nullptr;

  void SetUp() override {
    eventDispatcher = std::make_shared<::testing::NiceMock<test::MockEventDispatcher>>();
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

  /// A source for a file of interleaved @p samples, wired to the destination.
  StreamSourceNode *addStreamSource(
      const std::vector<float> &samples,
      StreamSourceOptions options,
      int fileSampleRate = SAMPLE_RATE,
      int channelCount = 1) {
    test::writeFloatWavFile(path, samples, fileSampleRate, channelCount);
    return addStreamSourceForPath(std::move(options));
  }

  /// A source for whatever is at `path`, which may be nothing, wired to the destination.
  StreamSourceNode *addStreamSourceForPath(StreamSourceOptions options) {
    options.source = decoding::LocalFileSource{.path = path};
    streamSourceControlNode = graph->addNode(std::make_unique<StreamSourceNode>(context, options));
    EXPECT_TRUE(graph->addEdge(streamSourceControlNode, destinationControlNode).is_ok());
    return static_cast<StreamSourceNode *>(
        streamSourceControlNode->handle->audioNode->asAudioNode());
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

  /// Waits until the decoder has performed the latest seek and filled the frame channel, so that
  /// many chunks play without a gap.
  static void waitForDecoder(const StreamSourceNode &streamSource) {
    const auto &daemon = *streamSource.decodingDaemon_;
    const auto isReady = [&] {
      // Before the cursors: until the seek is done they may still count chunks it will drop.
      if (daemon.isSeekPending()) {
        return false;
      }
      const auto queuedChunks =
          daemon.frameSender_.sendCursor() - daemon.frameReader_.frameReceiver_.rcvCursor();
      return queuedChunks >= decoding::FRAME_CHANNEL_CAPACITY - 1;
    };
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!isReady() && std::chrono::steady_clock::now() < deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(isReady()) << "the decoder did not fill the frame channel";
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

  std::vector<long> renderUntilEnded(const StreamSourceNode &streamSource) {
    return renderUntil([&](const std::vector<long> &) { return streamSource.hasEnded(); });
  }

  /// Renders until the source ends or @p frameCount frames were heard, for a source that must do
  /// only one of the two.
  std::vector<long> renderUntilEndedOrHeard(
      const StreamSourceNode &streamSource,
      size_t frameCount) {
    return renderUntil([&](const std::vector<long> &frameNumbers) {
      return streamSource.hasEnded() || frameNumbers.size() >= frameCount;
    });
  }

  /// Expects @p heard to be the file from @p startFrame on, without a gap. The first
  /// @ref FADED_FRAMES samples are not compared: a fade changes them.
  static void expectPlayedFrom(const std::vector<long> &heard, long startFrame) {
    ASSERT_GT(heard.size(), FADED_FRAMES + 1);
    for (size_t frame = FADED_FRAMES + 1; frame < heard.size(); ++frame) {
      ASSERT_EQ(heard[frame], heard[frame - 1] + 1) << "at frame " << frame;
    }
    // What was heard beyond the frames played is the fade out before them.
    const long framesPlayed = heard.back() - startFrame;
    EXPECT_LE(framesPlayed, static_cast<long>(heard.size()) + 1);
    EXPECT_GE(framesPlayed, static_cast<long>(heard.size()) - RENDER_QUANTUM_SIZE);
  }

  static long playedFrames(const StreamSourceNode &streamSource) {
    return std::lround(streamSource.getCurrentTime() * SAMPLE_RATE);
  }

  static bool isSilent(const std::vector<float> &samples) {
    return std::ranges::all_of(samples, [](float sample) { return sample == 0.0F; });
  }

  /// Payloads of the @p eventName events the audio thread sends from now on.
  std::shared_ptr<std::vector<AudioEventPayload>> recordEvents(AudioEvent eventName) {
    using ::testing::_;
    auto payloads = std::make_shared<std::vector<AudioEventPayload>>();
    ON_CALL(*eventDispatcher, dispatchEventFromAudioThread(_, eventName, _, _))
        .WillByDefault([payloads](auto &, auto, auto, AudioEventPayload &&payload) {
          payloads->push_back(std::move(payload));
          return true;
        });
    return payloads;
  }

  /// Puts @p decoder in place of the one that opened the file. Call before start().
  static void replaceDecoder(
      StreamSourceNode &streamSource,
      std::unique_ptr<decoding::AudioDecoderBackend> decoder) {
    auto &daemon = *streamSource.decodingDaemon_;
    daemon.requestStop();
    daemon.daemonThread_.join();
    daemon.frameReader_.dropQueuedChunks();
    daemon.decoder_ = std::move(decoder);
    daemon.daemonRunning_.store(true);
    daemon.daemonThread_ = std::thread(&decoding::DecodingDaemon::threadFunction, &daemon);
  }

  static void markAsLive(StreamSourceNode &streamSource) {
    streamSource.isLive_ = true;
  }

  static bool holdsDecoder(const StreamSourceNode &streamSource) {
    return streamSource.decodingDaemon_ != nullptr;
  }

  /// Whether the decoding thread polls for work instead of waiting to be woken.
  static bool isDecoderAwake(const StreamSourceNode &streamSource) {
    return holdsDecoder(streamSource) && !streamSource.decodingDaemon_->idle_.load();
  }

  static bool isDrainingTail(const StreamSourceNode &streamSource) {
    return streamSource.getCurrentTime() == streamSource.getDuration() && !streamSource.hasEnded();
  }

  static void reportStall(StreamSourceNode &streamSource) {
    streamSource.bufferingStateDispatcher_.advance(/* hasData */ false, SAMPLE_RATE);
  }
};

} // namespace audioapi

// NOLINTEND
