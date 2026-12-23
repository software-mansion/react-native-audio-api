#include <audioapi/core/graph/NodeHandle.h>
#include <audioapi/core/graph/RenderGraph.h>
#include <gtest/gtest.h>
#include <memory>
#include <utility>
#include <vector>
#include "TestGraphUtils.h"

namespace audioapi::graph {

// ---------------------------------------------------------------------------
// Test fixture
// ---------------------------------------------------------------------------
class RenderGraphTest : public ::testing::Test {
 protected:
  DisposerImpl<audioapi::DISPOSER_PAYLOAD_SIZE> disposer_{64};
  RenderGraph graph;

  // Helpers ----------------------------------------------------------------

  /// @brief Creates a shared NodeHandle with no node (for structural tests)
  std::shared_ptr<NodeHandle> makeHandle(size_t testId = 0) {
    auto h = std::make_shared<NodeHandle>(nullptr);
    return h;
  }

  /// @brief Creates a shared NodeHandle with a MockNode
  std::shared_ptr<NodeHandle> makeHandleWithNode(bool destructible = true) {
    std::unique_ptr<GraphObject> obj = std::make_unique<MockNode>(destructible);
    return std::make_shared<NodeHandle>(std::move(obj));
  }

  /// @brief Adds N nodes with test identifiers 0..N-1 and returns their handles
  std::vector<std::shared_ptr<NodeHandle>> addNodes(size_t n, bool withAudioNode = false) {
    std::vector<std::shared_ptr<NodeHandle>> handles;
    handles.reserve(n);
    for (size_t i = 0; i < n; i++) {
      auto h = withAudioNode ? makeHandleWithNode() : makeHandle(i);
      graph.addNode(h);
      graph[*h].test_node_identifier__ = i;
      handles.push_back(std::move(h));
    }
    return handles;
  }

  /// @brief Returns the test_node_identifier__ sequence after toposort
  std::vector<size_t> getOrder() {
    std::vector<size_t> order;
    order.reserve(graph.size());
    for (uint32_t i = 0; i < graph.size(); i++) {
      order.push_back(graph[i].test_node_identifier__);
    }
    return order;
  }

  /// @brief Returns position of testId in the current order
  int posOf(size_t testId) {
    for (uint32_t i = 0; i < graph.size(); i++) {
      if (graph[i].test_node_identifier__ == testId)
        return static_cast<int>(i);
    }
    return -1;
  }
};

// =====================================================================
// addNode
// =====================================================================

TEST_F(RenderGraphTest, AddNode_AssignsSequentialIndices) {
  auto h0 = makeHandle();
  auto h1 = makeHandle();
  auto h2 = makeHandle();
  graph.addNode(h0);
  graph.addNode(h1);
  graph.addNode(h2);

  EXPECT_EQ(graph.indexOf(*h0), 0u);
  EXPECT_EQ(graph.indexOf(*h1), 1u);
  EXPECT_EQ(graph.indexOf(*h2), 2u);
  EXPECT_EQ(graph.size(), 3u);
}

TEST_F(RenderGraphTest, AddNode_EmptyGraph) {
  EXPECT_TRUE(graph.empty());
  EXPECT_EQ(graph.size(), 0u);
}

// =====================================================================
// Topological sort — simple chain
// =====================================================================

TEST_F(RenderGraphTest, TopoSort_LinearChain) {
  // 0 -> 1 -> 2  (inputs: 1 has 0, 2 has 1)
  auto h = addNodes(3);
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[2]].input_head, graph.indexOf(*h[1]));

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_LT(posOf(0), posOf(1));
  EXPECT_LT(posOf(1), posOf(2));
}

TEST_F(RenderGraphTest, TopoSort_ReversedInsertion) {
  // Insert in reverse but edges say 0 -> 1 -> 2
  auto h = addNodes(3);
  // Wire: 2 needs 1, 1 needs 0
  graph.pool().push(graph[*h[2]].input_head, graph.indexOf(*h[1]));
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_LT(posOf(0), posOf(1));
  EXPECT_LT(posOf(1), posOf(2));
}

// =====================================================================
// Topological sort — diamond
// =====================================================================

TEST_F(RenderGraphTest, TopoSort_Diamond) {
  //     0
  //    / \
  //   1   2
  //    \ /
  //     3
  auto h = addNodes(4);
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[2]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[3]].input_head, graph.indexOf(*h[1]));
  graph.pool().push(graph[*h[3]].input_head, graph.indexOf(*h[2]));

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_LT(posOf(0), posOf(1));
  EXPECT_LT(posOf(0), posOf(2));
  EXPECT_LT(posOf(1), posOf(3));
  EXPECT_LT(posOf(2), posOf(3));
}

// =====================================================================
// Topological sort — multi-input fan-in
// =====================================================================

TEST_F(RenderGraphTest, TopoSort_FanIn) {
  // 0, 1, 2 all feed into 3
  auto h = addNodes(4);
  graph.pool().push(graph[*h[3]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[3]].input_head, graph.indexOf(*h[1]));
  graph.pool().push(graph[*h[3]].input_head, graph.indexOf(*h[2]));

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_LT(posOf(0), posOf(3));
  EXPECT_LT(posOf(1), posOf(3));
  EXPECT_LT(posOf(2), posOf(3));
}

// =====================================================================
// Topological sort — disconnected components
// =====================================================================

TEST_F(RenderGraphTest, TopoSort_DisconnectedComponents) {
  // Two separate chains: 0->1   2->3
  auto h = addNodes(4);
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[3]].input_head, graph.indexOf(*h[2]));

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_LT(posOf(0), posOf(1));
  EXPECT_LT(posOf(2), posOf(3));
}

// =====================================================================
// Topological sort — single node (no edges)
// =====================================================================

TEST_F(RenderGraphTest, TopoSort_SingleNode) {
  auto h = addNodes(1);

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_EQ(graph.size(), 1u);
  EXPECT_EQ(posOf(0), 0);
}

// =====================================================================
// Topological sort — no-op when not dirty
// =====================================================================

TEST_F(RenderGraphTest, TopoSort_SkippedWhenNotDirty) {
  auto h = addNodes(3);
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[2]].input_head, graph.indexOf(*h[1]));

  graph.markDirty();
  graph.sortAndCompact();

  auto orderAfterFirst = getOrder();

  // process again without marking dirty — order should stay identical
  graph.sortAndCompact();

  EXPECT_EQ(getOrder(), orderAfterFirst);
}

// =====================================================================
// Compaction — orphaned leaf with canBeDestructed=true
// =====================================================================

TEST_F(RenderGraphTest, Compact_RemovesOrphanedDestructibleLeaf) {
  // 3 nodes: 0 -> 1 -> 2, mark node 2 as orphaned
  auto h = addNodes(3, /*withAudioNode=*/true);
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[2]].input_head, graph.indexOf(*h[1]));
  graph[*h[2]].orphaned = true;

  // also clear node 2's inputs so it qualifies (orphaned + no inputs + canBeDestructed)
  graph.pool().freeAll(graph[*h[2]].input_head);

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_EQ(graph.size(), 2u);
  // Node 2 should be gone
  EXPECT_EQ(posOf(2), -1);
}

// =====================================================================
// Compaction — orphaned node with inputs is NOT removed
// =====================================================================

TEST_F(RenderGraphTest, Compact_KeepsOrphanedNodeWithInputs) {
  auto h = addNodes(2, /*withAudioNode=*/true);
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));
  graph[*h[1]].orphaned = true;

  graph.markDirty();
  graph.sortAndCompact();

  // Node 1 is orphaned but still has inputs — should stay
  EXPECT_EQ(graph.size(), 2u);
}

// =====================================================================
// Compaction — orphaned node with canBeDestructed=false is NOT removed
// =====================================================================

TEST_F(RenderGraphTest, Compact_KeepsNonDestructible) {
  auto h0 = makeHandleWithNode(/*destructible=*/true);
  auto h1 = makeHandleWithNode(/*destructible=*/false); // can't be destructed

  graph.addNode(h0);
  graph[*h0].test_node_identifier__ = 0;
  graph.addNode(h1);
  graph[*h1].test_node_identifier__ = 1;

  graph[*h1].orphaned = true;
  // h1 has no inputs, is orphaned, but canBeDestructed() returns false

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_EQ(graph.size(), 2u); // still 2 — node 1 stays
}

// =====================================================================
// Compaction — canBeDestructed becomes true later
// =====================================================================

TEST_F(RenderGraphTest, Compact_RemovesOnceDestructible) {
  auto h0 = makeHandleWithNode(/*destructible=*/true);
  auto h1 = makeHandleWithNode(/*destructible=*/false);

  graph.addNode(h0);
  graph[*h0].test_node_identifier__ = 0;
  graph.addNode(h1);
  graph[*h1].test_node_identifier__ = 1;

  graph[*h1].orphaned = true;

  graph.markDirty();
  graph.sortAndCompact(); // first pass: node 1 stays (not destructible)
  EXPECT_EQ(graph.size(), 2u);

  // Now make it destructible
  auto *mockNode = dynamic_cast<MockNode *>(h1->audioNode.get());
  ASSERT_NE(mockNode, nullptr);
  mockNode->setDestructible(true);

  graph.sortAndCompact(); // second pass: node 1 should be removed
  EXPECT_EQ(graph.size(), 1u);
  EXPECT_EQ(posOf(1), -1);
}

// =====================================================================
// Compaction — handle indices are updated correctly
// =====================================================================

TEST_F(RenderGraphTest, Compact_UpdatesHandleIndices) {
  auto h = addNodes(4, /*withAudioNode=*/true);
  // Chain: 0 -> 1 -> 2 -> 3
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[2]].input_head, graph.indexOf(*h[1]));
  graph.pool().push(graph[*h[3]].input_head, graph.indexOf(*h[2]));

  graph.markDirty();
  graph.sortAndCompact();

  // Now orphan node 1 (remove its inputs so it can be deleted)
  graph[*h[1]].orphaned = true;
  graph.pool().freeAll(graph[*h[1]].input_head);

  // Also remove node 1 from node 2's inputs (otherwise it references a deleted node)
  graph.pool().remove(graph[*h[2]].input_head, graph.indexOf(*h[1]));

  graph.sortAndCompact();

  // After compaction: 3 nodes remain (0, 2, 3)
  EXPECT_EQ(graph.size(), 3u);

  // Each surviving handle's index should match its actual position
  for (uint32_t i = 0; i < graph.size(); i++) {
    EXPECT_EQ(graph.indexOf(*graph[i].handle), i);
  }
}

// =====================================================================
// Compaction — multiple orphaned nodes at once
// =====================================================================

TEST_F(RenderGraphTest, Compact_MultipleOrphans) {
  auto h = addNodes(5, /*withAudioNode=*/true);
  // No edges — all independent
  graph[*h[1]].orphaned = true;
  graph[*h[3]].orphaned = true;

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_EQ(graph.size(), 3u);
  EXPECT_NE(posOf(0), -1);
  EXPECT_EQ(posOf(1), -1);
  EXPECT_NE(posOf(2), -1);
  EXPECT_EQ(posOf(3), -1);
  EXPECT_NE(posOf(4), -1);

  // Verify handle indices
  for (uint32_t i = 0; i < graph.size(); i++) {
    EXPECT_EQ(graph.indexOf(*graph[i].handle), i);
  }
}

// =====================================================================
// Compaction — cascading removal (input removed causes downstream to become leaf)
// =====================================================================

TEST_F(RenderGraphTest, Compact_CascadingRemoval) {
  // 0 -> 1 (orphaned), node 1 has no other inputs
  // After removing 1, no further cascade because 0 is not orphaned
  auto h = addNodes(2, /*withAudioNode=*/true);
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));

  // Orphan node 0 — it has no inputs, so it's removable
  graph[*h[0]].orphaned = true;

  graph.markDirty();
  graph.sortAndCompact();

  // Node 0 should be removed (orphaned, no inputs, destructible)
  // Node 1 still references old index of 0 in its inputs — that input will be cleaned on next process()
  EXPECT_EQ(graph.size(), 1u);
}

// =====================================================================
// Compaction — empty graph after removing all nodes
// =====================================================================

TEST_F(RenderGraphTest, Compact_RemoveAllNodes) {
  auto h = addNodes(3, /*withAudioNode=*/true);
  graph[*h[0]].orphaned = true;
  graph[*h[1]].orphaned = true;
  graph[*h[2]].orphaned = true;

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_EQ(graph.size(), 0u);
  EXPECT_TRUE(graph.empty());
}

// =====================================================================
// Process on empty graph — no crash
// =====================================================================

TEST_F(RenderGraphTest, Process_EmptyGraph) {
  graph.sortAndCompact();
  EXPECT_EQ(graph.size(), 0u);
}

// =====================================================================
// MarkDirty — multiple calls are idempotent
// =====================================================================

TEST_F(RenderGraphTest, MarkDirty_Idempotent) {
  auto h = addNodes(2);
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));

  graph.markDirty();
  graph.markDirty();
  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_EQ(graph.size(), 2u);
  EXPECT_LT(posOf(0), posOf(1));
}

// =====================================================================
// Toposort — complex multi-layer DAG
// =====================================================================

TEST_F(RenderGraphTest, TopoSort_ComplexDAG) {
  //   0    1
  //   |\ / |
  //   | 2  |
  //   |/ \ |
  //   3   4
  //    \ /
  //     5
  auto h = addNodes(6);
  graph.pool().push(graph[*h[2]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[2]].input_head, graph.indexOf(*h[1]));
  graph.pool().push(graph[*h[3]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[3]].input_head, graph.indexOf(*h[2]));
  graph.pool().push(graph[*h[4]].input_head, graph.indexOf(*h[2]));
  graph.pool().push(graph[*h[4]].input_head, graph.indexOf(*h[1]));
  graph.pool().push(graph[*h[5]].input_head, graph.indexOf(*h[3]));
  graph.pool().push(graph[*h[5]].input_head, graph.indexOf(*h[4]));

  graph.markDirty();
  graph.sortAndCompact();

  // Check all dependency constraints
  EXPECT_LT(posOf(0), posOf(2));
  EXPECT_LT(posOf(1), posOf(2));
  EXPECT_LT(posOf(0), posOf(3));
  EXPECT_LT(posOf(2), posOf(3));
  EXPECT_LT(posOf(2), posOf(4));
  EXPECT_LT(posOf(1), posOf(4));
  EXPECT_LT(posOf(3), posOf(5));
  EXPECT_LT(posOf(4), posOf(5));
}

// =====================================================================
// Successive process calls — interleaved add & compact
// =====================================================================

TEST_F(RenderGraphTest, TopoSort_NodeOnACycleIgnoresItsInputs) {
  // Feedback delay: 0 = source, 1 = delay, 2 = gain, 3 = destination.
  // source -> delay -> gain -> delay, delay -> destination. ControlGraph marks
  // the delay as lying on a cycle, so only its outgoing edges order it.
  auto breaker = std::make_unique<CycleBreakerMockNode>();
  breaker->setBreaksCycle(true);
  std::vector<std::shared_ptr<NodeHandle>> h = {
      makeHandleWithNode(),
      std::make_shared<NodeHandle>(std::move(breaker)),
      makeHandleWithNode(),
      makeHandleWithNode(),
  };
  for (size_t i = 0; i < h.size(); i++) {
    graph.addNode(h[i]);
    graph[*h[i]].test_node_identifier__ = i;
  }
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[2]));
  graph.pool().push(graph[*h[2]].input_head, graph.indexOf(*h[1]));
  graph.pool().push(graph[*h[3]].input_head, graph.indexOf(*h[1]));

  graph.markDirty();
  graph.sortAndCompact();

  ASSERT_EQ(graph.size(), 4u);
  EXPECT_LT(posOf(1), posOf(2));
  EXPECT_LT(posOf(1), posOf(3));
}

TEST_F(RenderGraphTest, Compaction_OrphanedCycleIsRemoved) {
  // 0 <-> 1 feed each other and nothing else feeds them.
  auto h = addNodes(2, /*withAudioNode=*/true);
  graph.pool().push(graph[*h[0]].input_head, graph.indexOf(*h[1]));
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));
  graph[*h[0]].orphaned = true;
  graph[*h[1]].orphaned = true;

  graph.sortAndCompact();

  EXPECT_EQ(graph.size(), 0u);
}

TEST_F(RenderGraphTest, Compaction_OrphanedCycleWithALiveInputStays) {
  // 0 <-> 1 feed each other, and the live node 2 still feeds 0.
  auto h = addNodes(3, /*withAudioNode=*/true);
  graph.pool().push(graph[*h[0]].input_head, graph.indexOf(*h[1]));
  graph.pool().push(graph[*h[1]].input_head, graph.indexOf(*h[0]));
  graph.pool().push(graph[*h[0]].input_head, graph.indexOf(*h[2]));
  graph[*h[0]].orphaned = true;
  graph[*h[1]].orphaned = true;

  graph.sortAndCompact();

  EXPECT_EQ(graph.size(), 3u);
}

TEST_F(RenderGraphTest, Process_AddAndRemoveInterleaved) {
  auto h0 = makeHandleWithNode();
  auto h1 = makeHandleWithNode();
  graph.addNode(h0);
  graph[*h0].test_node_identifier__ = 0;
  graph.addNode(h1);
  graph[*h1].test_node_identifier__ = 1;

  graph.markDirty();
  graph.sortAndCompact();
  EXPECT_EQ(graph.size(), 2u);

  // Orphan 0, add 2
  graph[*h0].orphaned = true;
  auto h2 = makeHandleWithNode();
  graph.addNode(h2);
  graph[*h2].test_node_identifier__ = 2;

  graph.markDirty();
  graph.sortAndCompact();

  EXPECT_EQ(graph.size(), 2u);
  EXPECT_EQ(posOf(0), -1);
  EXPECT_NE(posOf(1), -1);
  EXPECT_NE(posOf(2), -1);
}

} // namespace audioapi::graph
