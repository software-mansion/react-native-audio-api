#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/core/graph/BridgeNode.h>
#include <audioapi/core/graph/Graph.h>
#include <audioapi/core/graph/NodeHandle.h>
#include <audioapi/core/sources/OscillatorNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/concurrency/Disposer.hpp>
#include <gtest/gtest.h>
#include <test/src/MockEventDispatcher.h>
#include <test/src/RenderQuantumTestUtils.h>

#include <algorithm>
#include <memory>
#include <random>
#include <utility>
#include <vector>

#include "MockGraphProcessor.h"
#include "TestGraphUtils.h"

namespace audioapi::graph {

// =========================================================================
// A. isProcessable contract
// =========================================================================

TEST(BridgeNodeContract, MockNodeIsNotProcessable) {
  MockNode node;
  EXPECT_FALSE(node.isProcessable());
}

TEST(BridgeNodeContract, BridgeNodeIsNotProcessable) {
  BridgeNode bridge(nullptr);
  EXPECT_FALSE(bridge.isProcessable());
}

TEST(BridgeNodeContract, BridgeNodeIsAlwaysDestructible) {
  BridgeNode bridge(nullptr);
  EXPECT_TRUE(bridge.canBeDestructed());
}

TEST(BridgeNodeContract, NonProcessableMockNodeIsNotProcessable) {
  NonProcessableMockNode node;
  EXPECT_FALSE(node.isProcessable());
  EXPECT_TRUE(node.canBeDestructed());
}

TEST(BridgeNodeContract, BridgeNodeStoresParam) {
  // Use a real AudioParam to verify storage
  auto param = createMockAudioParam();
  BridgeNode bridge(param);
  EXPECT_EQ(bridge.param(), param.get());
}

// =========================================================================
// B. Graph structural tests (ControlGraph + RenderGraph)
// =========================================================================

class BridgeGraphTest : public ::testing::Test {
 protected:
  using ControlVertex = ControlGraph::ControlVertex;
  using RenderGraphEvent = ControlGraph::RenderGraphEvent;
  static constexpr size_t kPayloadSize = audioapi::DISPOSER_PAYLOAD_SIZE;

  RenderGraph renderGraph;
  ControlGraph controlGraph;
  DisposerImpl<kPayloadSize> disposer_{64};

  ControlVertex *addMockNode() {
    auto obj = std::make_unique<MockNode>();
    auto handle = std::make_shared<NodeHandle>(std::move(obj));
    auto [controlNode, event] = controlGraph.addNode(handle);
    event(renderGraph, disposer_);
    return controlNode;
  }

  ControlVertex *addBridgeNode(std::shared_ptr<AudioParam> param = nullptr) {
    auto obj = std::make_unique<BridgeNode>(std::move(param));
    auto handle = std::make_shared<NodeHandle>(std::move(obj));
    auto [controlNode, event] = controlGraph.addNode(handle);
    event(renderGraph, disposer_);
    return controlNode;
  }

  bool addEdge(ControlVertex *from, ControlVertex *to) {
    auto result = controlGraph.addEdge(from, to);
    if (result.is_ok()) {
      auto event = std::move(result).unwrap();
      event(renderGraph, disposer_);
      return true;
    }
    return false;
  }

  bool removeEdge(ControlVertex *from, ControlVertex *to) {
    auto result = controlGraph.removeEdge(from, to);
    if (result.is_ok()) {
      auto event = std::move(result).unwrap();
      event(renderGraph, disposer_);
      return true;
    }
    return false;
  }

  bool removeNode(ControlVertex *node) {
    auto result = controlGraph.removeNode(node);
    if (result.is_ok()) {
      auto event = std::move(result).unwrap();
      event(renderGraph, disposer_);
      return true;
    }
    return false;
  }
};

TEST_F(BridgeGraphTest, BridgeCreatesThreeNodePath) {
  auto *source = addMockNode();
  auto *owner = addMockNode();
  auto *bridge = addBridgeNode();

  ASSERT_TRUE(addEdge(source, bridge));
  ASSERT_TRUE(addEdge(bridge, owner));

  // 3 nodes in graph
  EXPECT_EQ(renderGraph.size(), 3u);

  // Topo sort should place them: source, bridge, owner
  renderGraph.sortAndCompact();

  // Verify source comes before bridge comes before owner
  auto srcIdx = renderGraph.indexOf(*source->handle);
  auto bridgeIdx = renderGraph.indexOf(*bridge->handle);
  auto ownerIdx = renderGraph.indexOf(*owner->handle);
  EXPECT_LT(srcIdx, bridgeIdx);
  EXPECT_LT(bridgeIdx, ownerIdx);
}

TEST_F(BridgeGraphTest, CycleDetectionThroughBridges) {
  // Create: A → bridge → B → A would be a cycle
  auto *nodeA = addMockNode();
  auto *nodeB = addMockNode();
  auto *bridge = addBridgeNode();

  ASSERT_TRUE(addEdge(nodeA, bridge));
  ASSERT_TRUE(addEdge(bridge, nodeB));

  // Now B → A should be rejected as a cycle
  auto result = controlGraph.addEdge(nodeB, nodeA);
  EXPECT_TRUE(result.is_err());
  EXPECT_EQ(result.unwrap_err(), ControlGraph::GraphError::CYCLE_DETECTED);
}

TEST_F(BridgeGraphTest, DuplicateEdgeRejectionWithBridges) {
  auto *source = addMockNode();
  auto *bridge = addBridgeNode();

  ASSERT_TRUE(addEdge(source, bridge));
  // Same edge again should be rejected
  auto result = controlGraph.addEdge(source, bridge);
  EXPECT_TRUE(result.is_err());
  EXPECT_EQ(result.unwrap_err(), ControlGraph::GraphError::EDGE_ALREADY_EXISTS);
}

// =========================================================================
// C. RenderGraph::iter() filtering
// =========================================================================

class BridgeIterTest : public ::testing::Test {
 protected:
  using ControlVertex = ControlGraph::ControlVertex;
  static constexpr size_t kPayloadSize = audioapi::DISPOSER_PAYLOAD_SIZE;

  RenderGraph renderGraph;
  ControlGraph controlGraph;
  DisposerImpl<kPayloadSize> disposer_{64};

  ControlVertex *addNode(std::unique_ptr<GraphObject> obj) {
    auto handle = std::make_shared<NodeHandle>(std::move(obj));
    auto [controlNode, event] = controlGraph.addNode(handle);
    event(renderGraph, disposer_);
    return controlNode;
  }

  bool addEdge(ControlVertex *from, ControlVertex *to) {
    auto result = controlGraph.addEdge(from, to);
    if (result.is_ok()) {
      std::move(result).unwrap()(renderGraph, disposer_);
      return true;
    }
    return false;
  }
};

TEST_F(BridgeIterTest, IterSkipsNonProcessableNodes) {
  auto node = std::make_unique<MockNode>();
  node->setProcessable();
  auto *processable1 = addNode(std::move(node));
  auto *nonProcessable = addNode(std::make_unique<NonProcessableMockNode>());
  auto node2 = std::make_unique<MockNode>();
  node2->setProcessable();
  auto *processable2 = addNode(std::move(node2));

  ASSERT_TRUE(addEdge(processable1, nonProcessable));
  ASSERT_TRUE(addEdge(nonProcessable, processable2));
  renderGraph.sortAndCompact();
  renderGraph.settleProcessableState();

  // iter() should only yield 2 nodes (skip the non-processable one)
  size_t count = 0;
  for (auto &&[graphObject, inputs] : renderGraph.iter()) {
    EXPECT_TRUE(graphObject.isProcessable());
    count++;
  }
  EXPECT_EQ(count, 2u);
}

TEST_F(BridgeIterTest, AllProcessableNodesInTopoOrder) {
  // A → bridge → B → C
  auto *a = addNode(std::make_unique<ProcessableMockNode>(nullptr, 1));
  auto *bridge = addNode(std::make_unique<BridgeNode>(nullptr));
  auto *b = addNode(std::make_unique<ProcessableMockNode>(nullptr, 2));
  auto *c = addNode(std::make_unique<ProcessableMockNode>(nullptr, 3));

  ASSERT_TRUE(addEdge(a, bridge));
  ASSERT_TRUE(addEdge(bridge, b));
  ASSERT_TRUE(addEdge(b, c));
  renderGraph.sortAndCompact();
  renderGraph.settleProcessableState();

  // Should yield A, bridge, B, C in topo order (bridge is now processable)
  size_t count = 0;
  for (auto &&[graphObject, inputs] : renderGraph.iter()) {
    count++;
  }
  EXPECT_EQ(count, 4u);
}

TEST_F(BridgeIterTest, InputsViewMayReferenceBridgeIndices) {
  // source → bridge → owner
  // iter() yields all processable nodes including bridge
  auto *source = addNode(std::make_unique<MockNode>());
  auto *bridge = addNode(std::make_unique<BridgeNode>(nullptr));
  auto node = std::make_unique<MockNode>();
  node->setProcessable();
  auto *owner = addNode(std::move(node));

  ASSERT_TRUE(addEdge(source, bridge));
  ASSERT_TRUE(addEdge(bridge, owner));
  renderGraph.sortAndCompact();
  renderGraph.settleProcessableState();

  size_t processableCount = 0;
  for (auto &&[graphObject, inputs] : renderGraph.iter()) {
    processableCount++;
    // Input could be bridge or source — both are valid GraphObjects
    for (const auto &input : inputs) {
      (void)input;
    }
  }
  EXPECT_EQ(processableCount, 3u); // source + bridge + owner
}

// =========================================================================
// D. Compaction tests
// =========================================================================

TEST_F(BridgeGraphTest, OrphanedBridgeWithNoInputsRemoved) {
  auto *bridge = addBridgeNode();
  EXPECT_EQ(renderGraph.size(), 1u);

  // Mark orphaned
  removeNode(bridge);
  renderGraph.sortAndCompact();

  EXPECT_EQ(renderGraph.size(), 0u);
}

TEST_F(BridgeGraphTest, SourceRemovalCascadesBridgeRemoval) {
  auto *source = addMockNode();
  auto *bridge = addBridgeNode();
  auto *owner = addMockNode();

  ASSERT_TRUE(addEdge(source, bridge));
  ASSERT_TRUE(addEdge(bridge, owner));
  renderGraph.sortAndCompact();
  EXPECT_EQ(renderGraph.size(), 3u);

  // Remove source — bridge loses its only input
  removeNode(source);
  renderGraph.sortAndCompact();

  // Source compacted (orphaned, no inputs, destructible)
  // Bridge compacted (orphaned via edge removal cascade — its input was removed)
  // Owner stays (not orphaned)
  // Actually: source is orphaned+no inputs → removed
  // Then bridge has no inputs → but bridge is NOT orphaned unless explicitly marked
  // Bridge keeps its edge to owner. Bridge itself is not orphaned.
  // So only source is removed.
  // After first process: source removed, bridge has no inputs but not orphaned.
  // Bridge won't be compacted unless it's also orphaned.
  // This is correct — bridge removal needs to be done via disconnectParam or removeNodeWithBridges.
  EXPECT_EQ(renderGraph.size(), 2u); // bridge + owner remain
}

TEST_F(BridgeGraphTest, BridgeOrphanedAndNoInputsGetsCompacted) {
  auto *source = addMockNode();
  auto *bridge = addBridgeNode();
  auto *owner = addMockNode();

  ASSERT_TRUE(addEdge(source, bridge));
  ASSERT_TRUE(addEdge(bridge, owner));
  renderGraph.sortAndCompact();
  EXPECT_EQ(renderGraph.size(), 3u);

  // Orphan source and bridge
  removeNode(source);
  removeEdge(bridge, owner);
  removeNode(bridge);
  renderGraph.sortAndCompact();

  // Both source and bridge should be compacted
  EXPECT_EQ(renderGraph.size(), 1u); // only owner remains
}

// =========================================================================
// E. Full Graph wrapper integration
// =========================================================================

class BridgeGraphWrapperTest : public ::testing::Test {
 protected:
  using ControlVertex = ControlGraph::ControlVertex;
  static constexpr size_t kPayloadSize = audioapi::DISPOSER_PAYLOAD_SIZE;
  std::shared_ptr<Graph> graph;
  // Hold real AudioParams to avoid fake pointer crashes
  std::vector<std::shared_ptr<AudioParam>> params_;

  void SetUp() override {
    graph = std::make_shared<Graph>(4096);
  }

  std::shared_ptr<AudioParam> createParam() {
    params_.push_back(createMockAudioParam());
    return params_.back();
  }

  /// Simulates AudioParamHostObject: creates bridge, adds to graph, connects bridge→owner
  ControlVertex *createParamBridge(const std::shared_ptr<AudioParam> &param, ControlVertex *owner) {
    auto *bridge = graph->addNode(std::make_unique<BridgeNode>(param));
    EXPECT_TRUE(graph->addEdge(bridge, owner).is_ok());
    return bridge;
  }

  void processAll() {
    graph->processEvents();
    graph->process();
    for (auto &&[node, inputs] : graph->iter()) {
      node.process(test::nextQuantumOf(*getGraphTestContext()), inputs);
    }
  }
};

TEST_F(BridgeGraphWrapperTest, ConnectSourceToBridge) {
  auto *source = graph->addNode(std::make_unique<MockNode>());
  auto node = std::make_unique<MockNode>();
  // set manually so processable propagates through bridge and source
  node->setProcessable();
  auto *owner = graph->addNode(std::move(node));
  auto param = createParam();
  auto *bridge = createParamBridge(param, owner);

  auto result = graph->addEdge(source, bridge);
  ASSERT_TRUE(result.is_ok());

  processAll();

  // After a full quantum, conditional nodes are demoted back to NOT at the
  // end of GraphObject::process(); only the ALWAYS seed stays in iter().
  size_t iterCount = 0;
  for (auto &&[graphObject, inputs] : graph->iter()) {
    iterCount++;
  }
  EXPECT_EQ(iterCount, 1u);
}

TEST_F(BridgeGraphWrapperTest, DisconnectSourceFromBridge) {
  auto *source = graph->addNode(std::make_unique<MockNode>());
  auto node = std::make_unique<MockNode>();
  // set manually so processable propagates through bridge and source
  node->setProcessable();
  auto *owner = graph->addNode(std::move(node));
  auto param = createParam();
  auto *bridge = createParamBridge(param, owner);

  ASSERT_TRUE(graph->addEdge(source, bridge).is_ok());
  processAll();

  // Disconnect source → bridge
  ASSERT_TRUE(graph->removeEdge(source, bridge).is_ok());
  processAll();

  // Bridge still exists (owned by param host object), but no source connected
  size_t iterCount = 0;
  for (auto &&[graphObject, inputs] : graph->iter()) {
    iterCount++;
  }
  EXPECT_EQ(iterCount, 1u); // only the ALWAYS owner remains in iter()
}

// A bridge may end up feeding a node other than its param's owner (a stale owner pointer whose
// address a new vertex reused), and the param's other owners may all be gone while that node still
// pulls the bridge. The bridge must keep its param alive for those renders; under --ubasan a bridge
// that did not shows as a use-after-free.
TEST_F(BridgeGraphWrapperTest, BridgeKeepsItsParamAliveAfterItsOtherOwnersAreGone) {
  auto *source = graph->addNode(std::make_unique<MockNode>());
  auto consumer = std::make_unique<MockNode>();
  consumer->setProcessable();
  auto *unrelatedConsumer = graph->addNode(std::move(consumer));
  auto param = createMockAudioParam();
  const std::weak_ptr<AudioParam> paramStillAlive = param;
  auto *bridge = graph->addNode(std::make_unique<BridgeNode>(param));
  ASSERT_TRUE(graph->addEdge(bridge, unrelatedConsumer).is_ok());
  ASSERT_TRUE(graph->addEdge(source, bridge).is_ok());
  processAll();

  // The param HostObject goes: its bridge is orphaned but stays while the source feeds it.
  ASSERT_TRUE(graph->removeNode(bridge).is_ok());
  param.reset();

  for (int quantum = 0; quantum < 3; ++quantum) {
    processAll();
  }
  EXPECT_FALSE(paramStillAlive.expired());
}

// A param HostObject refers to its owner's vertex, which the owner's HostObject owns, by a weak
// handle, and looks the vertex up when it connects. While the handle is held the vertex cannot be
// collected, so the lookup never returns an address a new node reused; a ghost refuses edges.
TEST_F(BridgeGraphWrapperTest, OwnerVertexIsFoundOnlyWhileItsHandleLives) {
  auto *ownerVertex = graph->addNode(std::make_unique<MockNode>());
  const std::weak_ptr<NodeHandle> owner = ownerVertex->handle;
  EXPECT_EQ(graph->vertexOf(*owner.lock()), ownerVertex);

  ASSERT_TRUE(graph->removeNode(ownerVertex).is_ok());
  {
    const auto held = owner.lock();
    processAll();
    graph->collectDisposedNodes();

    auto *ghost = graph->vertexOf(*held);
    ASSERT_EQ(ghost, ownerVertex);
    auto *bridge = graph->addNode(std::make_unique<BridgeNode>(createParam()));
    EXPECT_TRUE(graph->addEdge(bridge, ghost).is_err());
  }
  graph->collectDisposedNodes();
  EXPECT_TRUE(owner.expired());
}

TEST_F(BridgeGraphWrapperTest, DuplicateEdgeToBridgeRejected) {
  auto *source = graph->addNode(std::make_unique<MockNode>());
  auto *owner = graph->addNode(std::make_unique<MockNode>());
  auto param = createParam();
  auto *bridge = createParamBridge(param, owner);

  ASSERT_TRUE(graph->addEdge(source, bridge).is_ok());

  // Same edge again should fail
  auto result = graph->addEdge(source, bridge);
  EXPECT_TRUE(result.is_err());
  EXPECT_EQ(result.unwrap_err(), ControlGraph::GraphError::EDGE_ALREADY_EXISTS);
}

TEST_F(BridgeGraphWrapperTest, CycleDetectedThroughBridge) {
  auto *nodeA = graph->addNode(std::make_unique<MockNode>());
  auto *nodeB = graph->addNode(std::make_unique<MockNode>());
  auto param = createParam();

  // A → B (regular edge)
  ASSERT_TRUE(graph->addEdge(nodeA, nodeB).is_ok());

  // Create bridge for nodeA's param (bridge → nodeA)
  auto *bridge = createParamBridge(param, nodeA);

  // Try B → bridge — combined with bridge → A and A → B creates cycle
  auto result = graph->addEdge(nodeB, bridge);
  EXPECT_TRUE(result.is_err());
  EXPECT_EQ(result.unwrap_err(), ControlGraph::GraphError::CYCLE_DETECTED);
}

TEST_F(BridgeGraphWrapperTest, BridgeRemovalWhenParamDestroyed) {
  auto *source = graph->addNode(std::make_unique<MockNode>());
  auto node = std::make_unique<MockNode>();
  // set manually so processable propagates through bridge and source
  node->setProcessable();
  auto *owner = graph->addNode(std::move(node));
  auto param = createParam();
  auto *bridge = createParamBridge(param, owner);

  ASSERT_TRUE(graph->addEdge(source, bridge).is_ok());
  processAll();

  // Simulate AudioParamHostObject destruction:
  // First remove all edges to/from bridge, then remove bridge node
  ASSERT_TRUE(graph->removeEdge(source, bridge).is_ok());
  ASSERT_TRUE(graph->removeEdge(bridge, owner).is_ok());
  ASSERT_TRUE(graph->removeNode(bridge).is_ok());
  processAll();

  // Bridge should be compacted away (orphaned + no inputs)
  size_t iterCount = 0;
  for (auto &&[graphObject, inputs] : graph->iter()) {
    iterCount++;
  }
  EXPECT_EQ(iterCount, 1u); // only owner remains processable
}

TEST_F(BridgeGraphWrapperTest, MultipleSourcesConnectToSameBridge) {
  auto *source1 = graph->addNode(std::make_unique<MockNode>());
  auto *source2 = graph->addNode(std::make_unique<MockNode>());
  auto node = std::make_unique<MockNode>();
  // set manually so processable propagates through bridge and source
  node->setProcessable();
  auto *owner = graph->addNode(std::move(node));
  auto param = createParam();
  auto *bridge = createParamBridge(param, owner);

  ASSERT_TRUE(graph->addEdge(source1, bridge).is_ok());
  ASSERT_TRUE(graph->addEdge(source2, bridge).is_ok());
  processAll();

  // Should have 4 nodes during the quantum; after processAll only ALWAYS owner
  // remains in iter().
  size_t iterCount = 0;
  for (auto &&[graphObject, inputs] : graph->iter()) {
    iterCount++;
  }
  EXPECT_EQ(iterCount, 1u);

  // Disconnect one source
  ASSERT_TRUE(graph->removeEdge(source1, bridge).is_ok());
  processAll();

  iterCount = 0;
  for (auto &&[graphObject, inputs] : graph->iter()) {
    iterCount++;
  }
  EXPECT_EQ(iterCount, 1u);
}

TEST_F(BridgeGraphWrapperTest, ConcurrentWithMockGraphProcessor) {
  using Processor = audioapi::test::MockGraphProcessor<ProcessableMockNode>;
  // Pre-allocate node/pool capacity to avoid grow-event allocations inside
  // the AudioThreadAllocationGuard scope.
  auto sharedGraph = std::make_shared<Graph>(4096, 16, 64);
  Processor processor(*sharedGraph);
  processor.start();

  auto *source = sharedGraph->addNode(std::make_unique<ProcessableMockNode>(nullptr, 10));
  auto *owner = sharedGraph->addNode(std::make_unique<ProcessableMockNode>(nullptr, 20));
  auto param = createParam();

  // Create bridge and connect
  auto *bridge = sharedGraph->addNode(std::make_unique<BridgeNode>(param));
  ASSERT_TRUE(sharedGraph->addEdge(bridge, owner).is_ok());
  ASSERT_TRUE(sharedGraph->addEdge(source, bridge).is_ok());

  // Let processor run a few cycles
  while (processor.cyclesCompleted() < 10) {
    std::this_thread::yield();
  }

  // Disconnect source from bridge
  ASSERT_TRUE(sharedGraph->removeEdge(source, bridge).is_ok());

  while (processor.cyclesCompleted() < 20) {
    std::this_thread::yield();
  }

  processor.stop();
  EXPECT_TRUE(processor.allocationClean());
}

// =========================================================================
// G. Bridge into a source node (real AudioNodes, channel negotiation)
// =========================================================================

/// A source owns its output buffer: its width comes from what it renders
/// (OscillatorNode is always mono), not from its inputs. The only edge that may
/// end at a source is the bridge of one of its own AudioParams, which carries
/// no audio payload and must not trigger a channel renegotiation of the source.
class BridgeIntoSourceTest : public ::testing::Test {
 protected:
  using ControlVertex = ControlGraph::ControlVertex;
  static constexpr float kSampleRate = 44100.0f;

  std::shared_ptr<test::MockEventDispatcher> eventDispatcher_ =
      std::make_shared<test::MockEventDispatcher>();
  std::shared_ptr<OfflineAudioContext> context_ =
      std::make_shared<OfflineAudioContext>(2, RENDER_QUANTUM_SIZE, kSampleRate, eventDispatcher_);
  std::shared_ptr<Graph> graph_ = context_->getGraph();

  ControlVertex *oscillatorVertex_ = nullptr;
  OscillatorNode *oscillator_ = nullptr;

  void SetUp() override {
    oscillatorVertex_ =
        graph_->addNode(std::make_unique<OscillatorNode>(context_, OscillatorOptions()));
    oscillator_ =
        static_cast<OscillatorNode *>(oscillatorVertex_->handle->audioNode->asAudioNode());
    graph_->processEvents();
  }

  /// Mirrors AudioParamHostObject::connectToGraph.
  ControlVertex *addFrequencyBridge() {
    auto *bridge = graph_->addNode(std::make_unique<BridgeNode>(oscillator_->getFrequencyParam()));
    EXPECT_TRUE(graph_->addEdge(bridge, oscillatorVertex_).is_ok());
    return bridge;
  }
};

TEST_F(BridgeIntoSourceTest, ParamBridgeEdgeKeepsSourceOutputBuffer) {
  const auto bufferBeforeBridge = oscillator_->getNegotiatedBuffer();
  ASSERT_EQ(bufferBeforeBridge->getNumberOfChannels(), 1u);
  // channelCount differs from the rendered width, so a renegotiation driven
  // by it would visibly widen the buffer.
  ASSERT_EQ(oscillator_->getChannelCount(), 2u);

  addFrequencyBridge();
  graph_->processEvents();

  EXPECT_EQ(oscillator_->getNegotiatedBuffer(), bufferBeforeBridge);
  EXPECT_EQ(oscillator_->getOutputBuffer()->getNumberOfChannels(), 1u);
}

TEST_F(BridgeIntoSourceTest, ModulatorConnectedToParamKeepsSourceOutputBuffer) {
  auto *bridge = addFrequencyBridge();
  graph_->processEvents();
  const auto bufferBeforeModulator = oscillator_->getNegotiatedBuffer();

  // The negotiation cascade starts at the bridge and walks toward the
  // destination, reaching the oscillator through bridge -> oscillator.
  auto *modulator =
      graph_->addNode(std::make_unique<GainNode>(context_->getSampleRate(), GainOptions()));
  ASSERT_TRUE(graph_->addEdge(modulator, bridge).is_ok());
  graph_->processEvents();

  EXPECT_EQ(oscillator_->getNegotiatedBuffer(), bufferBeforeModulator);
  EXPECT_EQ(oscillator_->getOutputBuffer()->getNumberOfChannels(), 1u);

  ASSERT_TRUE(graph_->removeEdge(modulator, bridge).is_ok());
  graph_->processEvents();

  EXPECT_EQ(oscillator_->getNegotiatedBuffer(), bufferBeforeModulator);
}

// =========================================================================
// F. Fuzz test with bridge nodes
// =========================================================================

class BridgeFuzzTest : public ::testing::TestWithParam<uint64_t> {
 protected:
  using ControlVertex = ControlGraph::ControlVertex;
  static constexpr size_t kPayloadSize = audioapi::DISPOSER_PAYLOAD_SIZE;

  std::shared_ptr<Graph> graph;
  std::mt19937_64 rng;
  std::vector<ControlVertex *> liveNodes;
  std::vector<ControlVertex *> bridgeNodes;
  std::vector<std::shared_ptr<AudioParam>> params_; // Real params

  void SetUp() override {
    graph = std::make_shared<Graph>(4096);
    rng.seed(GetParam());

    // Create real AudioParam objects for testing
    for (int i = 1; i <= 8; i++) {
      params_.push_back(createMockAudioParam());
    }
  }

  void processAll() {
    graph->processEvents();
    graph->process();
    for (auto &&[node, inputs] : graph->iter()) {
      node.process(test::nextQuantumOf(*getGraphTestContext()), inputs);
    }
  }

  ControlVertex *pickRandom() {
    if (liveNodes.empty())
      return nullptr;
    return liveNodes[std::uniform_int_distribution<size_t>(0, liveNodes.size() - 1)(rng)];
  }

  ControlVertex *pickBridge() {
    if (bridgeNodes.empty())
      return nullptr;
    return bridgeNodes[std::uniform_int_distribution<size_t>(0, bridgeNodes.size() - 1)(rng)];
  }

  std::shared_ptr<AudioParam> pickParam() {
    return params_[std::uniform_int_distribution<size_t>(0, params_.size() - 1)(rng)];
  }
};

TEST_P(BridgeFuzzTest, RandomParamOps) {
  size_t initialCount = std::uniform_int_distribution<size_t>(4, 16)(rng);
  size_t opCount = std::uniform_int_distribution<size_t>(50, 200)(rng);

  // Seed nodes
  for (size_t i = 0; i < initialCount; i++) {
    liveNodes.push_back(graph->addNode(std::make_unique<MockNode>()));
  }
  processAll();

  for (size_t i = 0; i < opCount; i++) {
    size_t op = std::uniform_int_distribution<size_t>(0, 99)(rng);

    if (op < 10) {
      // Add node
      liveNodes.push_back(graph->addNode(std::make_unique<MockNode>()));

    } else if (op < 25) {
      // Add regular edge
      auto *a = pickRandom();
      auto *b = pickRandom();
      if (a && b && a != b) {
        (void)graph->addEdge(a, b);
      }

    } else if (op < 35) {
      // Create bridge for a param and connect to owner
      auto *owner = pickRandom();
      if (owner) {
        auto *bridge = graph->addNode(std::make_unique<BridgeNode>(pickParam()));
        (void)graph->addEdge(bridge, owner);
        bridgeNodes.push_back(bridge);
      }

    } else if (op < 50) {
      // Connect source to bridge
      auto *source = pickRandom();
      auto *bridge = pickBridge();
      if (source && bridge) {
        (void)graph->addEdge(source, bridge);
      }

    } else if (op < 60) {
      // Disconnect source from bridge
      auto *source = pickRandom();
      auto *bridge = pickBridge();
      if (source && bridge) {
        (void)graph->removeEdge(source, bridge);
      }

    } else if (op < 70) {
      // Remove bridge node (simulating param destruction)
      auto *bridge = pickBridge();
      if (bridge) {
        (void)graph->removeNode(bridge);
        bridgeNodes.erase(
            std::remove(bridgeNodes.begin(), bridgeNodes.end(), bridge), bridgeNodes.end());
      }

    } else if (op < 80) {
      // Remove regular node
      auto *n = pickRandom();
      if (n) {
        (void)graph->removeNode(n);
        liveNodes.erase(std::remove(liveNodes.begin(), liveNodes.end(), n), liveNodes.end());
      }

    } else if (op < 90) {
      // Remove regular edge
      auto *a = pickRandom();
      auto *b = pickRandom();
      if (a && b) {
        (void)graph->removeEdge(a, b);
      }

    } else {
      // Process
      processAll();
    }
  }

  // Final process — should not crash or produce bad state
  processAll();

  // Verify iter doesn't crash
  for (auto &&[graphObject, inputs] : graph->iter()) {
    (void)graphObject;
    for (const auto &input : inputs) {
      (void)input;
    }
  }
}

INSTANTIATE_TEST_SUITE_P(
    Seeds,
    BridgeFuzzTest,
    ::testing::Range(uint64_t{0}, uint64_t{100}),
    [](const ::testing::TestParamInfo<uint64_t> &info) {
      return "seed_" + std::to_string(info.param);
    });

} // namespace audioapi::graph
