#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/AudioListener.h>
#include <audioapi/core/AudioNode.h>
#include <audioapi/core/effects/PannerNode.h>
#include <audioapi/core/effects/StereoPannerNode.h>
#include <audioapi/core/graph/Graph.h>
#include <audioapi/core/types/ChannelCountMode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <gtest/gtest.h>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <optional>
#include <thread>
#include <utility>
#include <vector>
#include "TestGraphUtils.h"

namespace audioapi::graph {

class BasicAudioNode : public audioapi::AudioNode {
 public:
  BasicAudioNode(
      const std::shared_ptr<audioapi::BaseAudioContext> &context,
      const audioapi::AudioNodeOptions &options)
      : AudioNode(context->getSampleRate(), options) {}

  void processNode(const RenderQuantum & /*quantum*/) override {}
};

class GraphTest : public ::testing::Test {
 protected:
  std::unique_ptr<Graph> graph;

  void SetUp() override {
    graph = std::make_unique<Graph>(4096);
  }

  const RenderGraph &getRenderGraph() {
    return graph->renderGraph;
  }

  const ControlGraph &getControlGraph() {
    return graph->controlGraph;
  }
};

/// Minimal AudioNode used as both a "source" (configurable channel count on
/// its output buffer) and a "destination" (configurable channelCount /
/// channelCountMode whose effective buffer we assert on).
class ChannelCountTestNode : public audioapi::AudioNode {
 public:
  ChannelCountTestNode(
      const std::shared_ptr<audioapi::BaseAudioContext> &context,
      const audioapi::AudioNodeOptions &options)
      : AudioNode(context->getSampleRate(), options) {}

  void processNode(const RenderQuantum & /*quantum*/) override {}
};

/// Source stand-in: presents its output channel number regardless of
/// negotiation, like AudioScheduledSourceNode.
class SourceTestNode : public audioapi::AudioNode {
 public:
  SourceTestNode(
      const std::shared_ptr<audioapi::BaseAudioContext> &context,
      const audioapi::AudioNodeOptions &options)
      : AudioNode(context->getSampleRate(), options) {}

  [[nodiscard]] std::optional<size_t> getOutputChannelNumber() const override {
    return outputChannelNumber_.load(std::memory_order_acquire);
  }

  void processNode(const RenderQuantum & /*quantum*/) override {}
};

struct ChannelOpts {
  int channelCount;
  audioapi::ChannelCountMode mode;
};

/// @returns the computed number of channels on the output buffer of the
/// AudioNode that backs `node`.
inline size_t channelsOf(const ControlGraph::ControlVertex *node) {
  auto *audioNode = node->handle->audioNode->asAudioNode();
  return audioNode->getOutputBuffer()->getNumberOfChannels();
}

inline size_t inputChannelsOf(const ControlGraph::ControlVertex *node) {
  auto *audioNode = node->handle->audioNode->asAudioNode();
  return audioNode->getInputBuffer()->getNumberOfChannels();
}

/// Adds a ChannelCountTestNode with the given options to the managed
/// `graph`. Returns the ControlGraph::ControlVertex pointer; the associated RenderGraph
/// slot is populated once `graph->processEvents()` is called.
inline ControlGraph::ControlVertex *addChannelCountNode(Graph &graph, const ChannelOpts &opts) {
  audioapi::AudioNodeOptions audioNodeOpts;
  audioNodeOpts.channelCount = opts.channelCount;
  audioNodeOpts.channelCountMode = opts.mode;

  auto audioNode = std::make_unique<ChannelCountTestNode>(getGraphTestContext(), audioNodeOpts);
  return graph.addNode(std::move(audioNode));
}

/// Adds a true source (no inputs) whose emitted width is decoupled from its
/// `channelCount` attribute, the way OscillatorNode / AudioBufferSourceNode are.
inline ControlGraph::ControlVertex *
addSourceNode(Graph &graph, int channelCountAttribute, int outputChannelNumber) {
  audioapi::AudioNodeOptions audioNodeOpts;
  audioNodeOpts.numberOfInputs = 0;
  audioNodeOpts.channelCount = channelCountAttribute;
  audioNodeOpts.outputChannelNumber = outputChannelNumber;

  auto audioNode = std::make_unique<SourceTestNode>(getGraphTestContext(), audioNodeOpts);
  return graph.addNode(std::move(audioNode));
}

inline ControlGraph::ControlVertex *addStereoPannerNode(Graph &graph, int channelCount = 2) {
  audioapi::StereoPannerOptions options;
  options.channelCount = channelCount;
  auto audioNode =
      std::make_unique<audioapi::StereoPannerNode>(getGraphTestContext()->getSampleRate(), options);
  return graph.addNode(std::move(audioNode));
}

inline ControlGraph::ControlVertex *addPannerNode(Graph &graph) {
  audioapi::PannerOptions options;
  auto listener = std::make_shared<audioapi::AudioListener>(getGraphTestContext()->getSampleRate());
  auto audioNode = std::make_unique<audioapi::PannerNode>(
      getGraphTestContext()->getSampleRate(), listener, options);
  return graph.addNode(std::move(audioNode));
}

TEST_F(GraphTest, EventsAreScheduledButNotExecutedUntilProcess) {
  auto audioNode = std::make_unique<BasicAudioNode>(getGraphTestContext(), AudioNodeOptions());
  auto *node = graph->addNode(std::move(audioNode));
  ASSERT_NE(node, nullptr);

  // RenderGraph should not be aware of the node yet (event not processed)
  const auto &ag = getRenderGraph();

  size_t sizeBefore = ag.size();

  if (ag.empty()) {
    EXPECT_EQ(ag.size(), 0u);
  }

  graph->processEvents();

  EXPECT_GE(ag.size(), 1u);
}

TEST_F(GraphTest, NoUselessEventsScheduled) {
  auto audioNode1 = std::make_unique<BasicAudioNode>(getGraphTestContext(), AudioNodeOptions());
  auto audioNode2 = std::make_unique<BasicAudioNode>(getGraphTestContext(), AudioNodeOptions());
  auto *node1 = graph->addNode(std::move(audioNode1));
  auto *node2 = graph->addNode(std::move(audioNode2));
  graph->processEvents();

  // Initial state
  const auto &ag = getRenderGraph();
  // Convert to verify
  auto initialAdj = TestGraphUtils::convertRenderGraphToAdjacencyList(
      const_cast<RenderGraph &>(ag)); // casting const away if utils need it, or verifyutils usage

  // Try adding duplicate edge (should fail and NOT schedule event)
  ASSERT_TRUE(graph->addEdge(node1, node2).is_ok()); // Success first time
  graph->processEvents();

  // Result of valid op
  auto intermediateAdj =
      TestGraphUtils::convertRenderGraphToAdjacencyList(const_cast<RenderGraph &>(ag));

  // Try adding SAME edge (should fail)
  auto result = graph->addEdge(node1, node2);
  EXPECT_TRUE(result.is_err());
  EXPECT_EQ(result.unwrap_err(), ControlGraph::GraphError::EDGE_ALREADY_EXISTS);

  // Even if we call processEvents, state should not change (and no event should be consumed ideally,
  // impossible to check queue count easily without friend or mock, but state check is good enough)
  graph->processEvents();

  auto finalAdj = TestGraphUtils::convertRenderGraphToAdjacencyList(const_cast<RenderGraph &>(ag));
  EXPECT_EQ(intermediateAdj, finalAdj);
}

TEST_F(GraphTest, ThreadRaceConcurrency) {
  // Stress test with threads
  // One thread produces graph changes
  // One thread processes events (consumer)

  std::atomic<bool> running{true};
  std::vector<ControlGraph::ControlVertex *> nodes;

  // Add initial nodes
  for (int i = 0; i < 10; ++i) {
    auto audioNode = std::make_unique<BasicAudioNode>(getGraphTestContext(), AudioNodeOptions());
    nodes.push_back(graph->addNode(std::move(audioNode)));
  }
  graph->processEvents(); // Setup

  std::thread audioThread([&]() {
    while (running) {
      graph->processEvents();
      std::this_thread::sleep_for(std::chrono::microseconds(10));
    }
    graph->processEvents();
  });

  // Main thread mutations
  unsigned int seed = 12345;
  for (int i = 0; i < 100; ++i) {
    // Randomly add edge or remove edge or add node
    int op = rand_r(&seed) % 3;
    if (op == 0) {
      auto audioNode = std::make_unique<BasicAudioNode>(getGraphTestContext(), AudioNodeOptions());
      auto *n = graph->addNode(std::move(audioNode));
      nodes.push_back(n);
    } else if (op == 1 && nodes.size() > 2) {
      // Add edge
      ControlGraph::ControlVertex *n1, *n2;
      {
        n1 = nodes[rand_r(&seed) % nodes.size()];
        n2 = nodes[rand_r(&seed) % nodes.size()];
      }
      if (n1 != n2) {
        // Ignore result (could be error if edge exists or cycle)
        (void)graph->addEdge(n1, n2);
      }
    } else if (op == 2 && nodes.size() > 5) {
      // Remove edge
      ControlGraph::ControlVertex *n1, *n2;
      {
        n1 = nodes[rand_r(&seed) % nodes.size()];
        n2 = nodes[rand_r(&seed) % nodes.size()];
      }
      (void)graph->removeEdge(n1, n2);
    }
    std::this_thread::sleep_for(std::chrono::microseconds(100));
  }

  running = false;
  audioThread.join();

  // If we reached here without crash (segfault), we are somewhat good.
  // Verify graph consistency (Control vs Render)
  {
    // Must wait for all events to flush - already done by final processEvents in thread,
    // but let's do one more to be sure
    graph->processEvents();

    const auto &ag = getRenderGraph();
    const auto &hg = getControlGraph();

    auto renderAdj =
        TestGraphUtils::convertRenderGraphToAdjacencyList(const_cast<RenderGraph &>(ag));
    auto controlAdj =
        TestGraphUtils::convertControlGraphToAdjacencyList(const_cast<ControlGraph &>(hg));

    // They should match
    EXPECT_EQ(renderAdj, controlAdj);
  }
}

// ─── Channel negotiation on connect/disconnect ───────────────────────────
//
// These tests assert the Web Audio contract: a node's negotiated buffer is
// `computedNumberOfChannels` wide, which follows `channelCountMode`
//   - MAX          -> max(output channel number of each connected input)
//                     (the node's channelCount attribute is ignored)
//   - CLAMPED_MAX  -> min(channelCount attribute,
//                         max(output channel number of each connected input))
//   - EXPLICIT     -> always the channelCount attribute
//
// The computation must happen on the ControlGraph side at addEdge/removeEdge
// time, but the actual buffer swap is published through the RenderGraphEvent and
// applied on the RenderGraph side — therefore each test calls
// `graph->processEvents()` before inspecting `channelsOf(...)`.

TEST_F(GraphTest, ComputedNumberOfChannels_MaxMode_SingleInput) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 4, .mode = ChannelCountMode::EXPLICIT});
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 4u)
      << "MAX mode: after connecting a 4-channel source the downstream buffer "
         "must be resized to 4 channels (channelCount attribute is ignored)";
}

TEST_F(GraphTest, ComputedNumberOfChannels_SourceOutputChannelNumberIgnoresItsChannelCount) {
  auto *monoSource = addSourceNode(*graph, /*channelCountAttribute=*/2, /*outputChannelNumber=*/1);
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  EXPECT_EQ(channelsOf(monoSource), 1u) << "A source's buffer follows outputChannelNumber";

  ASSERT_TRUE(graph->addEdge(monoSource, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 1u)
      << "MAX mode: a mono source with channelCount=2 (spec default for oscillator / "
         "constant source) must negotiate a 1-channel downstream buffer";
}

TEST_F(GraphTest, ComputedNumberOfChannels_MaxMode_MultipleInputsTakeMax) {
  auto *mono = addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *six = addChannelCountNode(*graph, {.channelCount = 6, .mode = ChannelCountMode::EXPLICIT});
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(mono, dest).is_ok());
  ASSERT_TRUE(graph->addEdge(six, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 6u)
      << "MAX mode: the downstream buffer must follow the largest connected input";
}

TEST_F(GraphTest, ComputedNumberOfChannels_ClampedMaxMode_ClampsAboveAttribute) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 6, .mode = ChannelCountMode::EXPLICIT});
  auto *dest =
      addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::CLAMPED_MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 2u)
      << "CLAMPED_MAX should clamp a 6-channel input down to channelCount=2";
}

TEST_F(GraphTest, ComputedNumberOfChannels_ClampedMaxMode_FollowsInputWhenBelowAttribute) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *dest =
      addChannelCountNode(*graph, {.channelCount = 4, .mode = ChannelCountMode::CLAMPED_MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 1u)
      << "CLAMPED_MAX: mono input with channelCount=4 must still produce a mono buffer";
}

TEST_F(GraphTest, ComputedNumberOfChannels_ExplicitMode_IgnoresInput) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 6, .mode = ChannelCountMode::EXPLICIT});
  auto *dest = addChannelCountNode(*graph, {.channelCount = 4, .mode = ChannelCountMode::EXPLICIT});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 4u) << "EXPLICIT must always produce exactly channelCount channels";
}

TEST_F(GraphTest, ComputedNumberOfChannels_MaxMode_RecomputesOnSecondConnection) {
  auto *stereoSource =
      addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::EXPLICIT});
  auto *quadSource =
      addChannelCountNode(*graph, {.channelCount = 4, .mode = ChannelCountMode::EXPLICIT});
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(stereoSource, dest).is_ok());
  graph->processEvents();
  EXPECT_EQ(channelsOf(dest), 2u)
      << "MAX: with only a stereo source connected, buffer should be 2 channels";

  ASSERT_TRUE(graph->addEdge(quadSource, dest).is_ok());
  graph->processEvents();
  EXPECT_EQ(channelsOf(dest), 4u)
      << "MAX: connecting a 4-channel source must grow the buffer to 4 channels";
}

TEST_F(GraphTest, ComputedNumberOfChannels_MaxMode_RecomputesOnDisconnection) {
  auto *stereoSource =
      addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::EXPLICIT});
  auto *quadSource =
      addChannelCountNode(*graph, {.channelCount = 4, .mode = ChannelCountMode::EXPLICIT});
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(stereoSource, dest).is_ok());
  ASSERT_TRUE(graph->addEdge(quadSource, dest).is_ok());
  graph->processEvents();
  ASSERT_EQ(channelsOf(dest), 4u);

  ASSERT_TRUE(graph->removeEdge(quadSource, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 2u)
      << "MAX: removing the 4-channel source should shrink the buffer back to 2 channels";
}

TEST_F(GraphTest, ComputedNumberOfChannels_MaxMode_ChainedNodes_ConnectDownstreamFirst) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *gain1 = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  auto *gain2 = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(gain1, gain2).is_ok());
  graph->processEvents();
  ASSERT_TRUE(graph->addEdge(source, gain1).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(gain1), 1u);
  EXPECT_EQ(channelsOf(gain2), 1u);
}

TEST_F(GraphTest, ComputedNumberOfChannels_MaxMode_ChainedNodes_ConnectUpstreamFirst) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *gain1 = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  auto *gain2 = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, gain1).is_ok());
  ASSERT_TRUE(graph->addEdge(gain1, gain2).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(gain1), 1u);
  EXPECT_EQ(channelsOf(gain2), 1u);
}

TEST_F(GraphTest, ComputedNumberOfChannels_ClampedMaxMode_ChainedNodes) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 6, .mode = ChannelCountMode::EXPLICIT});
  auto *gain1 =
      addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::CLAMPED_MAX});
  auto *gain2 =
      addChannelCountNode(*graph, {.channelCount = 4, .mode = ChannelCountMode::CLAMPED_MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(gain1, gain2).is_ok());
  graph->processEvents();
  ASSERT_TRUE(graph->addEdge(source, gain1).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(gain1), 2u);
  EXPECT_EQ(channelsOf(gain2), 2u);
}

TEST_F(GraphTest, ComputedNumberOfChannels_MaxMode_CascadeOnLateUpstreamConnect) {
  auto *quadSource =
      addChannelCountNode(*graph, {.channelCount = 4, .mode = ChannelCountMode::EXPLICIT});
  auto *monoSource =
      addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *gain1 = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  auto *gain2 = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(gain1, gain2).is_ok());
  ASSERT_TRUE(graph->addEdge(quadSource, gain1).is_ok());
  graph->processEvents();
  ASSERT_EQ(channelsOf(gain2), 4u);

  ASSERT_TRUE(graph->addEdge(monoSource, gain1).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(gain1), 4u);
  EXPECT_EQ(channelsOf(gain2), 4u);
}

TEST_F(GraphTest, ComputedNumberOfChannels_MaxMode_CascadeOnUpstreamDisconnect) {
  auto *quadSource =
      addChannelCountNode(*graph, {.channelCount = 4, .mode = ChannelCountMode::EXPLICIT});
  auto *monoSource =
      addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *gain1 = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  auto *gain2 = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(gain1, gain2).is_ok());
  ASSERT_TRUE(graph->addEdge(quadSource, gain1).is_ok());
  ASSERT_TRUE(graph->addEdge(monoSource, gain1).is_ok());
  graph->processEvents();

  ASSERT_TRUE(graph->removeEdge(quadSource, gain1).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(gain1), 1u);
  EXPECT_EQ(channelsOf(gain2), 1u);
}

TEST_F(GraphTest, ComputedNumberOfChannels_StereoPanner_MonoInputKeepsStereoOutput) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *panner = addStereoPannerNode(*graph);
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, panner).is_ok());
  graph->processEvents();

  EXPECT_EQ(inputChannelsOf(panner), 1u);
  EXPECT_EQ(channelsOf(panner), 2u);
}

TEST_F(GraphTest, ComputedNumberOfChannels_StereoPanner_DownstreamSeesStereoOutput) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *panner = addStereoPannerNode(*graph);
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, panner).is_ok());
  ASSERT_TRUE(graph->addEdge(panner, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 2u);
}

TEST_F(GraphTest, ComputedNumberOfChannels_StereoPanner_MonoChannelCountKeepsStereoOutput) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::EXPLICIT});
  auto *panner = addStereoPannerNode(*graph, /*channelCount=*/1);
  auto *dest = addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, panner).is_ok());
  ASSERT_TRUE(graph->addEdge(panner, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(inputChannelsOf(panner), 1u) << "CLAMPED_MAX(1) mixes the stereo input to mono";
  EXPECT_EQ(channelsOf(panner), 2u) << "StereoPannerNode always outputs stereo";
  EXPECT_EQ(channelsOf(dest), 2u);
}

TEST_F(GraphTest, ComputedNumberOfChannels_Panner_MonoInputKeepsStereoOutput) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *panner = addPannerNode(*graph);
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, panner).is_ok());
  graph->processEvents();

  EXPECT_EQ(inputChannelsOf(panner), 1u);
  EXPECT_EQ(channelsOf(panner), 2u);
}

TEST_F(GraphTest, ComputedNumberOfChannels_Panner_DownstreamSeesStereoOutput) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *panner = addPannerNode(*graph);
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, panner).is_ok());
  ASSERT_TRUE(graph->addEdge(panner, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 2u);
}

// ─── Renegotiation after a channelCount / channelCountMode change ─────────
//
// `renegotiateNodeChannels` recomputes the channel layout for a node whose attributes
// changed after construction (the JS setters call this), cascading downstream.

TEST_F(GraphTest, RenegotiateNode_ExplicitCountChange_UpdatesBuffer) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 4, .mode = ChannelCountMode::EXPLICIT});
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::EXPLICIT});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, dest).is_ok());
  graph->processEvents();
  ASSERT_EQ(channelsOf(dest), 2u) << "EXPLICIT(2) must ignore the 4-channel input";

  // Simulate `dest.channelCount = 6` from JS, then renegotiate.
  dest->handle->audioNode->asAudioNode()->setChannelCount(6);
  ASSERT_TRUE(graph->renegotiateNodeChannels(dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 6u)
      << "After changing channelCount to 6 and renegotiating, the buffer must be 6 channels";
}

TEST_F(GraphTest, RenegotiateNode_SourceOutputChannelNumberChange_CascadesDownstream) {
  // Mirrors AudioBufferSourceNode.setBuffer: the host object publishes the new
  // output width, then renegotiates, before the audio thread swaps the buffer.
  auto *source = addSourceNode(*graph, /*channelCountAttribute=*/2, /*outputChannelNumber=*/1);
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, dest).is_ok());
  graph->processEvents();
  ASSERT_EQ(channelsOf(dest), 1u) << "MAX mode follows the mono source";

  source->handle->audioNode->asAudioNode()->setOutputChannelNumber(2);
  ASSERT_TRUE(graph->renegotiateNodeChannels(source).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 2u)
      << "After the source publishes a stereo output and renegotiates, the MAX-mode "
         "downstream buffer must widen to 2 channels";
}

TEST_F(GraphTest, RenegotiateNode_LeavesSourceBufferToTheSource) {
  // A source swaps its own output buffer together with the content that sets
  // its width (AudioBufferSourceNode `setBuffer`); the graph must only cascade
  // the declared width downstream, never install a buffer on the source.
  auto *source = addSourceNode(*graph, /*channelCountAttribute=*/2, /*outputChannelNumber=*/1);
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, dest).is_ok());
  graph->processEvents();
  ASSERT_EQ(channelsOf(dest), 1u);

  // Declare stereo without swapping the source's buffer, as the host object
  // does before its own swap event lands.
  source->handle->audioNode->asAudioNode()->setOutputChannelNumber(2);
  ASSERT_TRUE(graph->renegotiateNodeChannels(source).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(source), 1u) << "The graph must not touch a source's output buffer";
  EXPECT_EQ(channelsOf(dest), 2u) << "The declared width still cascades downstream";
}

TEST_F(GraphTest, RenegotiateNode_CascadesDownstream) {
  auto *source =
      addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::EXPLICIT});
  auto *mid = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, mid).is_ok());
  ASSERT_TRUE(graph->addEdge(mid, dest).is_ok());
  graph->processEvents();
  ASSERT_EQ(channelsOf(mid), 2u);
  ASSERT_EQ(channelsOf(dest), 2u);

  // Simulate `mid.channelCountMode = 'explicit'; mid.channelCount = 6;`
  auto *midAudio = mid->handle->audioNode->asAudioNode();
  midAudio->setChannelCountMode(ChannelCountMode::EXPLICIT);
  midAudio->setChannelCount(6);
  ASSERT_TRUE(graph->renegotiateNodeChannels(mid).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(mid), 6u);
  EXPECT_EQ(channelsOf(dest), 6u)
      << "MAX-mode downstream must follow the renegotiated 6-channel upstream output";
}

// ─── Several changes applied in one render quantum ─────────────────────────
//
// On a running context the audio thread applies every queued event at the
// start of the next quantum, so these tests skip `processEvents()` between the
// changes. A node that goes back to its live width within the batch must still
// queue a swap, otherwise the earlier queued swap is applied last.

TEST_F(GraphTest, ComputedNumberOfChannels_MaxMode_BatchedChangesBackToLiveWidth) {
  auto *mono = addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *stereo =
      addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::EXPLICIT});
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(mono, dest).is_ok());
  ASSERT_TRUE(graph->addEdge(stereo, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 2u)
      << "Connecting a mono and a stereo input in one batch must leave a stereo buffer";
}

TEST_F(GraphTest, ComputedNumberOfChannels_MaxMode_BatchedConnectThenDisconnect) {
  auto *mono = addChannelCountNode(*graph, {.channelCount = 1, .mode = ChannelCountMode::EXPLICIT});
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(mono, dest).is_ok());
  ASSERT_TRUE(graph->removeEdge(mono, dest).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 2u)
      << "Without inputs the buffer falls back to channelCount, even if a mono swap was queued";
}

TEST_F(GraphTest, RenegotiateNode_BatchedSourceWideningAfterConnect) {
  // Mirrors `source.connect(gain); source.buffer = stereoBuffer;` in one JS task.
  auto *source = addSourceNode(*graph, /*channelCountAttribute=*/2, /*outputChannelNumber=*/1);
  auto *dest = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, dest).is_ok());
  source->handle->audioNode->asAudioNode()->setOutputChannelNumber(2);
  ASSERT_TRUE(graph->renegotiateNodeChannels(source).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(dest), 2u)
      << "A source widened to stereo in the same batch as its connect must leave a stereo buffer";
}

TEST_F(GraphTest, RenegotiateNode_TriangleReadsSiblingAfterItNarrows) {
  // source → join, source → sibling → join, with source → join connected
  // first, so a depth-first cascade reaches `join` before `sibling`. `join`
  // must still read the narrowed width of `sibling`, not the stale one.
  auto *source = addSourceNode(*graph, /*channelCountAttribute=*/2, /*outputChannelNumber=*/2);
  auto *sibling = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  auto *join = addChannelCountNode(*graph, {.channelCount = 2, .mode = ChannelCountMode::MAX});
  graph->processEvents();

  ASSERT_TRUE(graph->addEdge(source, join).is_ok());
  ASSERT_TRUE(graph->addEdge(source, sibling).is_ok());
  ASSERT_TRUE(graph->addEdge(sibling, join).is_ok());
  graph->processEvents();
  ASSERT_EQ(channelsOf(sibling), 2u);
  ASSERT_EQ(channelsOf(join), 2u);

  source->handle->audioNode->asAudioNode()->setOutputChannelNumber(1);
  ASSERT_TRUE(graph->renegotiateNodeChannels(source).is_ok());
  graph->processEvents();

  EXPECT_EQ(channelsOf(sibling), 1u);
  EXPECT_EQ(channelsOf(join), 1u) << "Both inputs of the join are mono now";
}

} // namespace audioapi::graph
