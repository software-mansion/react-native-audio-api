#include <audioapi/core/graph/ControlGraph.h>
#include <audioapi/core/graph/NodeHandle.h>
#include <audioapi/core/graph/RenderGraph.h>
#include <audioapi/utils/concurrency/Disposer.hpp>
#include <gtest/gtest.h>
#include <memory>
#include <utility>
#include <vector>
#include "TestGraphUtils.h"

namespace audioapi::graph {

class ControlGraphTest : public ::testing::Test {
 protected:
  static constexpr size_t kPayloadSize = audioapi::DISPOSER_PAYLOAD_SIZE;
  DisposerImpl<kPayloadSize> disposer_{64};

  void verifyAddEdge(
      ControlGraph &controlGraph,
      RenderGraph &renderGraph,
      size_t fromId,
      size_t toId,
      const std::vector<std::vector<size_t>> &expectedAdjacencyList) {
    // Find nodes by ID

    ControlGraph::ControlVertex *fromNode = nullptr;
    ControlGraph::ControlVertex *toNode = nullptr;

    for (auto *n : controlGraph.nodes) {
      if (n->test_node_identifier__ == fromId)
        fromNode = n;
      if (n->test_node_identifier__ == toId)
        toNode = n;
    }

    ASSERT_NE(fromNode, nullptr);
    ASSERT_NE(toNode, nullptr);

    // Snapshot pre-state
    auto initialAudioAdj = TestGraphUtils::convertRenderGraphToAdjacencyList(renderGraph);

    // Action
    auto result = controlGraph.addEdge(fromNode, toNode);
    ASSERT_TRUE(result.is_ok()) << "addEdge failed";

    // Verify RenderGraph UNCHANGED
    auto intermediateAudioAdj = TestGraphUtils::convertRenderGraphToAdjacencyList(renderGraph);
    EXPECT_EQ(initialAudioAdj, intermediateAudioAdj)
        << "RenderGraph changed before event execution";

    // Perform Event
    auto event = std::move(result).unwrap();
    event(renderGraph, disposer_);

    // Verify RenderGraph UPDATED and CONSISTENT
    auto finalAudioAdj = TestGraphUtils::convertRenderGraphToAdjacencyList(renderGraph);
    auto finalControlAdj = TestGraphUtils::convertControlGraphToAdjacencyList(controlGraph);

    EXPECT_EQ(finalAudioAdj, expectedAdjacencyList)
        << "RenderGraph does not match expected adjacency list";
    EXPECT_EQ(finalControlAdj, expectedAdjacencyList)
        << "ControlGraph does not match expected adjacency list";
  }

  ControlGraph::ControlVertex *findNode(const ControlGraph &controlGraph, size_t id) {
    for (auto *n : controlGraph.nodes) {
      if (n->test_node_identifier__ == id)
        return n;
    }
    return nullptr;
  }
};

TEST_F(ControlGraphTest, AddNode) {
  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph({
      {1, 2}, // 0 -> 1, 2
      {2},    // 1 -> 2
      {}      // 2
  });

  // Create a new handle and add it via ControlGraph
  auto handle = std::make_shared<NodeHandle>(nullptr);
  auto [controlNode, event] = controlGraph.addNode(handle);

  EXPECT_EQ(controlNode->handle, handle);
  controlNode->test_node_identifier__ = 3;

  // RenderGraph unchanged before event
  EXPECT_EQ(renderGraph.size(), 3u);

  event(renderGraph, disposer_);

  // After event: node added to RenderGraph
  EXPECT_EQ(renderGraph.size(), 4u);
  renderGraph[*handle].test_node_identifier__ = 3;

  auto adj = TestGraphUtils::convertRenderGraphToAdjacencyList(renderGraph);
  EXPECT_EQ(adj.size(), 4u);
}

TEST_F(ControlGraphTest, AddEdge_SimpleForward) {
  // 0 -> 1   2
  // Add 1 -> 2
  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph({
      {1}, // 0 -> 1
      {},  // 1
      {}   // 2
  });

  verifyAddEdge(
      controlGraph,
      renderGraph,
      1,
      2,
      {
          {1}, // 0 -> 1
          {2}, // 1 -> 2
          {}   // 2
      });
}

TEST_F(ControlGraphTest, AddEdge_SimpleReorder) {
  // 0, 1 (Independent, assume 0 creates before 1)
  // Add 1 -> 0
  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph({{}, {}});

  // Depending on implementation, making 1->0 implies 1 must be before 0.
  // Initial: 0, 1 (probably)
  // Expected: 1 -> 0

  verifyAddEdge(
      controlGraph,
      renderGraph,
      1,
      0,
      {
          {}, // 0
          {0} // 1 -> 0
      });
}

TEST_F(ControlGraphTest, AddEdge_TransitiveReorder) {
  // 0 -> 1 -> 2, 3
  // initial: 0, 1, 2, 3 (3 is likely last or first? usually makes linear)
  // Add 2 -> 3
  // If 3 was before 0 (unlikely if created in order), or 3 was isolated.
  // Let's force a scenario where target is 'behind' source in list but valid topological wise.

  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph({
      {1}, // 0->1
      {},  // 1
      {}   // 2
  });

  verifyAddEdge(controlGraph, renderGraph, 1, 2, {{1}, {2}, {}});
}

TEST_F(ControlGraphTest, AddEdge_BackwardsLinkRequiringSort) {
  // 0 -> 1
  // 2
  // Initial order likely: 0, 1, 2. (or 2, 0, 1).
  // Add 2 -> 0.
  // Ensure 2 becomes before 0.
  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph({{1}, {}, {}});

  verifyAddEdge(controlGraph, renderGraph, 2, 0, {{1}, {}, {0}});
}

TEST_F(ControlGraphTest, AddEdge_diamond) {
  // 0, 1, 2, 3
  // 0->1, 0->2.
  // Add 1->3.
  // Add 2->3.
  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph({{1, 2}, {}, {}, {}});

  verifyAddEdge(controlGraph, renderGraph, 1, 3, {{1, 2}, {3}, {}, {}});

  verifyAddEdge(controlGraph, renderGraph, 2, 3, {{1, 2}, {3}, {3}, {}});
}

TEST_F(ControlGraphTest, AddEdge_MultiInputOutput) {
  // 0 -> 2
  // 1 -> 2
  // Add 2 -> 3
  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph({{2}, {2}, {}, {}});

  verifyAddEdge(controlGraph, renderGraph, 2, 3, {{2}, {2}, {3}, {}});
}

TEST_F(ControlGraphTest, AddEdge_CycleDetection) {
  // 0 -> 1 -> 2
  // Try to add 2 -> 0 (Cycle)
  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph({
      {1}, // 0 -> 1
      {2}, // 1 -> 2
      {}   // 2
  });

  auto controlAdjBefore = TestGraphUtils::convertControlGraphToAdjacencyList(controlGraph);
  auto renderAdjBefore = TestGraphUtils::convertRenderGraphToAdjacencyList(renderGraph);

  ControlGraph::ControlVertex *node0 = findNode(controlGraph, 0);
  ControlGraph::ControlVertex *node2 = findNode(controlGraph, 2);

  // Try adding cycle 2->0
  auto result = controlGraph.addEdge(node2, node0);
  EXPECT_TRUE(result.is_err());
  EXPECT_EQ(result.unwrap_err(), ControlGraph::GraphError::CYCLE_DETECTED);

  // ControlGraph should NOT change
  auto controlAdjAfter = TestGraphUtils::convertControlGraphToAdjacencyList(controlGraph);
  EXPECT_EQ(controlAdjBefore, controlAdjAfter) << "ControlGraph modified despite cycle detection";

  // RenderGraph should NOT change (no event executed)
  auto renderAdjAfter = TestGraphUtils::convertRenderGraphToAdjacencyList(renderGraph);
  EXPECT_EQ(renderAdjBefore, renderAdjAfter) << "RenderGraph modified";
}

TEST_F(ControlGraphTest, AddEdge_LargeSpecificGraph) {
  // Create two separate chains and link them
  // Chain 1: 0->1->2->3->4
  // Chain 2: 5->6->7->8->9
  // Add 4->5

  std::vector<std::vector<size_t>> adj(10);
  for (int i = 0; i < 4; ++i)
    adj[i] = {static_cast<size_t>(i + 1)};
  adj[4] = {};
  for (int i = 5; i < 9; ++i)
    adj[i] = {static_cast<size_t>(i + 1)};
  adj[9] = {};

  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph(adj);

  std::vector<std::vector<size_t>> expectedAdj = adj;
  expectedAdj[4].push_back(5);

  verifyAddEdge(controlGraph, renderGraph, 4, 5, expectedAdj);
}

TEST_F(ControlGraphTest, AddEdge_GridInterconnect) {
  // 0  1  2
  // |  |  |
  // 3  4  5
  //
  // Connections: 0->3, 1->4, 2->5
  // Add 3->4 (valid)
  // Add 4->2 (valid, requires 4 before 2? No, 1->4->2... so 1 before 2)

  std::vector<std::vector<size_t>> adj(6);
  adj[0] = {3};
  adj[1] = {4};
  adj[2] = {5};

  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph(adj);

  auto expected = adj;
  expected[3].push_back(4);
  verifyAddEdge(controlGraph, renderGraph, 3, 4, expected);

  expected[4].push_back(2);
  verifyAddEdge(controlGraph, renderGraph, 4, 2, expected);

  // Now we have path 0->3->4->2->5
  // And 1->4->2->5
  // If we try 5->0 -> Cycle (5 reachable from 0)

  auto controlAdjBefore = TestGraphUtils::convertControlGraphToAdjacencyList(controlGraph);
  ControlGraph::ControlVertex *node5 = findNode(controlGraph, 5);
  ControlGraph::ControlVertex *node0 = findNode(controlGraph, 0);

  auto result = controlGraph.addEdge(node5, node0);
  EXPECT_TRUE(result.is_err());
  EXPECT_EQ(controlAdjBefore, TestGraphUtils::convertControlGraphToAdjacencyList(controlGraph));
}

// ---------------------------------------------------------------------------
// BUG demonstration: ghost node in RenderGraph causes accepted cycle
// ---------------------------------------------------------------------------
//
// When a node is removed from ControlGraph it is deleted immediately (edges torn
// down, pointer freed).  The corresponding RenderGraph event only marks the
// node as `orphaned` — it stays in the vector with all its edges until
// compaction eventually removes it.
//
// This creates a window where ControlGraph no longer "sees" the node, so its
// cycle-detection (hasPath) can miss paths that still exist in RenderGraph.
// If a new edge is added through that blind-spot, RenderGraph ends up with a
// cycle and toposort produces garbage.
//
TEST_F(ControlGraphTest, RemoveNode_GhostNodeMustNotAllowCycle) {
  // Setup: chain  0 → 1 → 2
  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph({
      {1}, // 0 -> 1
      {2}, // 1 -> 2
      {}   // 2
  });

  ControlGraph::ControlVertex *node0 = findNode(controlGraph, 0);
  ControlGraph::ControlVertex *node1 = findNode(controlGraph, 1);
  ControlGraph::ControlVertex *node2 = findNode(controlGraph, 2);
  ASSERT_NE(node0, nullptr);
  ASSERT_NE(node1, nullptr);
  ASSERT_NE(node2, nullptr);

  // ── Step 1: remove node 1 from ControlGraph ──
  auto removeResult = controlGraph.removeNode(node1);
  ASSERT_TRUE(removeResult.is_ok());

  // Execute the remove-event on RenderGraph (only sets orphaned=true).
  auto removeEvent = std::move(removeResult).unwrap();
  removeEvent(renderGraph, disposer_);

  // RenderGraph still has the ghost: 0 → 1(orphaned) → 2
  EXPECT_EQ(renderGraph.size(), 3u);

  // ── Step 2: add edge 2 → 0 ──
  // Because node 1 still bridges 0→2 in RenderGraph, this would create
  // a cycle: 0 → 1 → 2 → 0.  ControlGraph MUST reject it.
  auto addResult = controlGraph.addEdge(node2, node0);

  EXPECT_TRUE(addResult.is_err()) << "ControlGraph should detect the cycle through the ghost node";
  EXPECT_EQ(addResult.unwrap_err(), ControlGraph::GraphError::CYCLE_DETECTED);
}

TEST_F(ControlGraphTest, RemoveAllEdges_SurvivesCompactionBeforeEventRuns) {
  // 0 (isolated, about to be removed)   1 -> 2 -> 3
  auto [renderGraph, controlGraph] = TestGraphUtils::createTestGraph({
      {},  // 0
      {2}, // 1 -> 2
      {3}, // 2 -> 3
      {}   // 3
  });

  auto removeNodeEvent = std::move(controlGraph.removeNode(findNode(controlGraph, 0))).unwrap();
  removeNodeEvent(renderGraph, disposer_);

  // The audio thread compacts node 0 out only after the JS thread has built the
  // disconnect event, so every render-graph position the event saw shifts by one.
  auto disconnectEvent = std::move(controlGraph.removeAllEdges(findNode(controlGraph, 1))).unwrap();
  renderGraph.sortAndCompact();
  ASSERT_EQ(renderGraph.size(), 3u);
  disconnectEvent(renderGraph, disposer_);

  std::vector<std::vector<size_t>> expected = {
      {},  // 0 (removed)
      {},  // 1
      {3}, // 2 -> 3
      {}   // 3
  };
  EXPECT_EQ(TestGraphUtils::convertRenderGraphToAdjacencyList(renderGraph), expected);
  EXPECT_EQ(TestGraphUtils::convertControlGraphToAdjacencyList(controlGraph), expected);
}

// ── Cycles through a cycle breaker ──────────────────────────────────────────

class ControlGraphCycleTest : public ControlGraphTest {
 protected:
  ControlGraph controlGraph;
  RenderGraph renderGraph;

  template <typename Node>
  ControlGraph::ControlVertex *addNode() {
    auto [vertex, event] =
        controlGraph.addNode(std::make_shared<NodeHandle>(std::make_unique<Node>()));
    event(renderGraph, disposer_);
    return vertex;
  }

  void connect(ControlGraph::ControlVertex *from, ControlGraph::ControlVertex *to) {
    auto result = controlGraph.addEdge(from, to);
    ASSERT_TRUE(result.is_ok());
    std::move(result).unwrap()(renderGraph, disposer_);
  }

  void disconnect(ControlGraph::ControlVertex *from, ControlGraph::ControlVertex *to) {
    auto result = controlGraph.removeEdge(from, to);
    ASSERT_TRUE(result.is_ok());
    std::move(result).unwrap()(renderGraph, disposer_);
  }

  static bool isBreakingCycle(const ControlGraph::ControlVertex *vertex) {
    return static_cast<const CycleBreakerMockNode &>(*vertex->handle->audioNode).isBreakingCycle();
  }
};

TEST_F(ControlGraphCycleTest, CycleThroughABreakerIsAcceptedAndMarkedUntilItBreaks) {
  auto *breaker = addNode<CycleBreakerMockNode>();
  auto *feedback = addNode<MockNode>();
  connect(breaker, feedback);
  EXPECT_FALSE(isBreakingCycle(breaker));

  connect(feedback, breaker);
  EXPECT_TRUE(isBreakingCycle(breaker));

  disconnect(feedback, breaker);
  EXPECT_FALSE(isBreakingCycle(breaker));
}

TEST_F(ControlGraphCycleTest, CycleBesideABreakerIsRejected) {
  // first -> breaker -> second -> first would be fine, but first -> second
  // -> first also closes a cycle that runs through no breaker.
  auto *first = addNode<MockNode>();
  auto *second = addNode<MockNode>();
  auto *breaker = addNode<CycleBreakerMockNode>();
  connect(first, breaker);
  connect(breaker, second);
  connect(first, second);

  auto result = controlGraph.addEdge(second, first);
  ASSERT_TRUE(result.is_err());
  EXPECT_EQ(result.unwrap_err(), ControlGraph::GraphError::CYCLE_DETECTED);
  EXPECT_FALSE(isBreakingCycle(breaker));
}

TEST_F(ControlGraphCycleTest, BreakerFeedingACycleIsNotMarked) {
  auto *loopBreaker = addNode<CycleBreakerMockNode>();
  auto *feedingBreaker = addNode<CycleBreakerMockNode>();
  auto *mix = addNode<MockNode>();
  connect(feedingBreaker, mix);
  connect(loopBreaker, mix);
  connect(mix, loopBreaker);

  EXPECT_TRUE(isBreakingCycle(loopBreaker));
  EXPECT_FALSE(isBreakingCycle(feedingBreaker));

  renderGraph.sortAndCompact();
  EXPECT_LT(renderGraph.indexOf(*feedingBreaker->handle), renderGraph.indexOf(*mix->handle));
}

} // namespace audioapi::graph
