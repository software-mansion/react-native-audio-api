#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/sources/MediaElementAudioSourceNode.h>
#include <audioapi/core/sources/StreamSourceNode.h>
#include <audioapi/core/utils/Constants.h>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

namespace audioapi {

// NOLINTBEGIN

namespace {
void appendU16LE(decoding::EncodedBytes &bytes, uint16_t value) {
  bytes.push_back(static_cast<uint8_t>(value & 0xFF));
  bytes.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

void appendU32LE(decoding::EncodedBytes &bytes, uint32_t value) {
  bytes.push_back(static_cast<uint8_t>(value & 0xFF));
  bytes.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
  bytes.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
  bytes.push_back(static_cast<uint8_t>((value >> 24) & 0xFF));
}

/// A mono 16-bit WAV holding `frameCount` frames of a constant half-scale sample.
decoding::EncodedBytes makeTestWavPcm16Mono(size_t frameCount) {
  constexpr uint16_t channels = 1;
  constexpr uint32_t sampleRate = 44100;
  constexpr uint16_t bitsPerSample = 16;
  constexpr uint16_t bytesPerSample = bitsPerSample / 8;
  constexpr uint16_t blockAlign = channels * bytesPerSample;
  constexpr uint32_t byteRate = sampleRate * blockAlign;

  const std::vector<int16_t> samples(frameCount, 16384);
  const uint32_t dataChunkSize = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
  const uint32_t riffChunkSize = 36 + dataChunkSize;

  decoding::EncodedBytes wav;
  wav.reserve(44 + dataChunkSize);

  wav.insert(wav.end(), {'R', 'I', 'F', 'F'});
  appendU32LE(wav, riffChunkSize);
  wav.insert(wav.end(), {'W', 'A', 'V', 'E'});

  wav.insert(wav.end(), {'f', 'm', 't', ' '});
  appendU32LE(wav, 16);
  appendU16LE(wav, 1);
  appendU16LE(wav, channels);
  appendU32LE(wav, sampleRate);
  appendU32LE(wav, byteRate);
  appendU16LE(wav, blockAlign);
  appendU16LE(wav, bitsPerSample);

  wav.insert(wav.end(), {'d', 'a', 't', 'a'});
  appendU32LE(wav, dataChunkSize);

  const auto *sampleBytes = reinterpret_cast<const uint8_t *>(samples.data());
  wav.insert(wav.end(), sampleBytes, sampleBytes + dataChunkSize);

  return wav;
}

/// Returns the concrete node behind a ControlVertex created via Graph::addNode
/// (the unique_ptr payload lives inside the NodeHandle).
template <typename NodeT>
NodeT *nodeOf(graph::ControlGraph::ControlVertex *controlNode) {
  return static_cast<NodeT *>(controlNode->handle->audioNode->asAudioNode());
}
} // namespace

class MediaElementAudioSourceNodeTest : public ::testing::Test {
 protected:
  using ControlVertex = graph::ControlGraph::ControlVertex;

  static constexpr int SAMPLE_RATE = 44100;
  static constexpr size_t SHORT_FILE_FRAMES = 4;
  static constexpr size_t HALF_SECOND_FILE_FRAMES = SAMPLE_RATE / 2;

  std::shared_ptr<test::MockEventDispatcher> eventDispatcher;
  std::shared_ptr<OfflineAudioContext> context;
  graph::Graph *graph = nullptr;
  ControlVertex *destinationControlNode = nullptr;

  void SetUp() override {
    eventDispatcher = std::make_shared<test::MockEventDispatcher>();
    context =
        std::make_shared<OfflineAudioContext>(2, 5 * SAMPLE_RATE, SAMPLE_RATE, eventDispatcher);
    auto destination = std::make_unique<AudioDestinationNode>(context->getSampleRate());
    graph = context->getGraph().get();
    destinationControlNode = graph->addNode(std::move(destination));
  }

  ControlVertex *addStreamSource(size_t frameCount) {
    StreamSourceOptions options;
    options.source = decoding::EncodedMemorySource{.data = makeTestWavPcm16Mono(frameCount)};
    return graph->addNode(std::make_unique<StreamSourceNode>(context, options));
  }

  /// A media element node wired to the destination, as an application would do.
  ControlVertex *addMediaElementSourceConnectedToDestination() {
    auto *mediaControlNode =
        graph->addNode(std::make_unique<MediaElementAudioSourceNode>(context->getSampleRate()));
    EXPECT_TRUE(graph->addEdge(mediaControlNode, destinationControlNode).is_ok());
    return mediaControlNode;
  }

  /// Renders one quantum through the real graph and returns the loudest
  /// sample that reached the destination.
  float renderQuantumPeak() {
    auto out =
        std::make_shared<DSPAudioBuffer>(RENDER_QUANTUM_SIZE, 2, static_cast<float>(SAMPLE_RATE));
    context->processGraph(out.get(), RENDER_QUANTUM_SIZE);
    float peak = 0.0f;
    for (size_t frame = 0; frame < RENDER_QUANTUM_SIZE; ++frame) {
      peak = std::max(peak, std::abs((*out->getChannel(0))[frame]));
    }
    return peak;
  }

  /// Renders until `condition` holds. The decoder fills its queue from another
  /// thread, so audio and the end of the file arrive after an unknown number
  /// of quanta.
  template <typename Condition>
  bool renderUntil(Condition condition) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
      const float peak = renderQuantumPeak();
      if (condition(peak)) {
        return true;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
  }

  static bool isAudible(float peak) {
    return peak > 0.1f;
  }

  /// What the graph sees when JS drops a node: its edges go, then the node.
  void releaseFromJs(ControlVertex *controlNode) {
    ASSERT_TRUE(graph->removeAllEdges(controlNode).is_ok());
    ASSERT_TRUE(graph->removeNode(controlNode).is_ok());
  }

  /// Whether the graph lets go of the node behind `handle`. Compaction runs on
  /// the render path and the handles captured by graph events are released by
  /// the disposer thread, so this takes an unknown number of quanta.
  bool isFreedAfterRendering(const std::weak_ptr<graph::NodeHandle> &handle) {
    return renderUntil([&](float) {
      graph->collectDisposedNodes();
      return handle.expired();
    });
  }
};

TEST_F(MediaElementAudioSourceNodeTest, ForwardsItsStreamSourceToTheDestination) {
  auto *streamSourceControlNode = addStreamSource(HALF_SECOND_FILE_FRAMES);
  auto *mediaControlNode = addMediaElementSourceConnectedToDestination();
  ASSERT_TRUE(graph->addEdge(streamSourceControlNode, mediaControlNode).is_ok());

  nodeOf<StreamSourceNode>(streamSourceControlNode)->start(0);

  EXPECT_TRUE(renderUntil(isAudible));
}

/// <Audio> replaces its stream source after every playthrough. The application's
/// media element node has to survive that and carry the replacement.
TEST_F(MediaElementAudioSourceNodeTest, OutlivesItsStreamSourceAndForwardsTheReplacement) {
  auto *mediaControlNode = addMediaElementSourceConnectedToDestination();

  auto *finishedControlNode = addStreamSource(SHORT_FILE_FRAMES);
  ASSERT_TRUE(graph->addEdge(finishedControlNode, mediaControlNode).is_ok());
  auto *finishedStreamSource = nodeOf<StreamSourceNode>(finishedControlNode);
  std::weak_ptr<graph::NodeHandle> finishedHandle = finishedControlNode->handle;
  finishedStreamSource->start(0);
  ASSERT_TRUE(renderUntil([&](float) { return finishedStreamSource->isFinished(); }));

  releaseFromJs(finishedControlNode);
  ASSERT_TRUE(isFreedAfterRendering(finishedHandle));
  EXPECT_FALSE(isAudible(renderQuantumPeak()));

  auto *replacementControlNode = addStreamSource(HALF_SECOND_FILE_FRAMES);
  ASSERT_TRUE(graph->addEdge(replacementControlNode, mediaControlNode).is_ok());
  nodeOf<StreamSourceNode>(replacementControlNode)->start(context->getCurrentTime());

  EXPECT_TRUE(renderUntil(isAudible));
}

TEST_F(MediaElementAudioSourceNodeTest, IsFreedOnceReleasedAfterItsStreamSourceFinished) {
  auto *mediaControlNode = addMediaElementSourceConnectedToDestination();
  auto *streamSourceControlNode = addStreamSource(SHORT_FILE_FRAMES);
  ASSERT_TRUE(graph->addEdge(streamSourceControlNode, mediaControlNode).is_ok());
  auto *streamSource = nodeOf<StreamSourceNode>(streamSourceControlNode);
  std::weak_ptr<graph::NodeHandle> mediaHandle = mediaControlNode->handle;
  std::weak_ptr<graph::NodeHandle> streamSourceHandle = streamSourceControlNode->handle;
  streamSource->start(0);
  ASSERT_TRUE(renderUntil([&](float) { return streamSource->isFinished(); }));

  releaseFromJs(streamSourceControlNode);
  releaseFromJs(mediaControlNode);

  EXPECT_TRUE(isFreedAfterRendering(streamSourceHandle));
  EXPECT_TRUE(isFreedAfterRendering(mediaHandle));
}

/// A playing <Audio> keeps sounding through a media element node the
/// application no longer references, like any playing source keeps its chain.
TEST_F(MediaElementAudioSourceNodeTest, StaysWhileItsStreamSourceIsPlaying) {
  auto *mediaControlNode = addMediaElementSourceConnectedToDestination();
  auto *streamSourceControlNode = addStreamSource(HALF_SECOND_FILE_FRAMES);
  ASSERT_TRUE(graph->addEdge(streamSourceControlNode, mediaControlNode).is_ok());
  std::weak_ptr<graph::NodeHandle> mediaHandle = mediaControlNode->handle;
  nodeOf<StreamSourceNode>(streamSourceControlNode)->start(0);
  ASSERT_TRUE(renderUntil(isAudible));

  ASSERT_TRUE(graph->removeNode(mediaControlNode).is_ok());
  for (int quantum = 0; quantum < 8; ++quantum) {
    EXPECT_TRUE(isAudible(renderQuantumPeak()));
    graph->collectDisposedNodes();
  }

  EXPECT_FALSE(mediaHandle.expired());
}

/// A stop time that comes while the source is paused ends it then; the pause
/// must not hide the stop from the render path.
TEST_F(MediaElementAudioSourceNodeTest, PausedStreamSourceFinishesAtItsStopTime) {
  auto *mediaControlNode = addMediaElementSourceConnectedToDestination();
  auto *streamSourceControlNode = addStreamSource(SHORT_FILE_FRAMES);
  ASSERT_TRUE(graph->addEdge(streamSourceControlNode, mediaControlNode).is_ok());
  auto *streamSource = nodeOf<StreamSourceNode>(streamSourceControlNode);

  streamSource->start(0);
  streamSource->pause();
  // Mid-quantum, so frame rounding cannot move the stop across a quantum boundary.
  streamSource->stop(2.5 * RENDER_QUANTUM_SIZE / SAMPLE_RATE);

  renderQuantumPeak();
  renderQuantumPeak();
  EXPECT_FALSE(streamSource->hasEnded());

  renderQuantumPeak(); // the quantum holding the stop time
  EXPECT_TRUE(streamSource->hasEnded());
  EXPECT_TRUE(streamSource->isFinished());
}

// NOLINTEND

} // namespace audioapi
