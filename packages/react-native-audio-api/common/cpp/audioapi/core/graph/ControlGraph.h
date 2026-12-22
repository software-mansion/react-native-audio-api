#pragma once

#include <audioapi/core/graph/NodeHandle.h>
#include <audioapi/core/graph/RenderGraph.h>
#include <audioapi/utils/FatFunction.hpp>
#include <audioapi/utils/Result.hpp>
#include <audioapi/utils/concurrency/Disposer.hpp>

#include <audioapi/utils/Macros.h>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace audioapi::graph {

inline constexpr size_t RENDER_GRAPH_EVENT_SIZE = 56;

class Graph;
class TestGraphUtils;

/// @brief Main-thread graph mirror that keeps structure in sync with RenderGraph.
///
/// Maintains adjacency lists (inputs / outputs) for O(V+E) cycle detection
/// via DFS. Every mutation produces a `RenderGraphEvent` lambda that, when executed on
/// the audio thread, applies the same structural change to RenderGraph.
///
/// Ghost nodes: when a node is removed it is marked `ghost = true` but its
/// edges are kept so that `hasPath` still sees paths through nodes that are
/// alive in RenderGraph. Ghosts are collected once RenderGraph releases its
/// shared_ptr (detected via `use_count() == 1`).
///
/// @note Use through the Graph wrapper for safety.
class ControlGraph {
 public:
  enum class GraphError : uint8_t {
    NODE_NOT_FOUND,
    CYCLE_DETECTED,
    EDGE_NOT_FOUND,
    EDGE_ALREADY_EXISTS,
  };

  /// Event that modifies RenderGraph to keep it consistent with ControlGraph.
  /// The second argument is the Disposer used to offload buffer deallocation.
  using RenderGraphEvent = FatFunction<
      RENDER_GRAPH_EVENT_SIZE,
      void(RenderGraph &, Disposer<audioapi::DISPOSER_PAYLOAD_SIZE> &)>;

  /// Per-node scratch used by graph traversals (e.g. hasPath).
  struct TraversalState {
    size_t term = 0;

    /// @return true if node was not yet visited in the current traversal term
    bool visit(size_t currentTerm);
  };

  /// A single node in the ControlGraph.
  struct ControlVertex {
    std::vector<ControlVertex *> inputs;  // reversed edges
    std::vector<ControlVertex *> outputs; // forward edges
    TraversalState traversalState;
    /// Control-side copy of `GraphObject::breaksCycle_`, as last sent to RenderGraph.
    bool breaksCycle = false;
    /// Visited stamp for channel-negotiation passes; `ControlGraph::channelLayoutTerm_`
    /// is bumped once per structural change.
    TraversalState channelLayoutTraversal;
    /// Width of the last negotiated buffer queued for the audio thread, seeded
    /// in `addNode` from the buffer built at construction (control thread only).
    /// Negotiation compares against this, not the live buffer: the live one
    /// still lacks swaps queued earlier in the same render quantum.
    size_t pendingChannelCount = 0;
    std::shared_ptr<NodeHandle> handle; // shared handle bridging to RenderGraph
    bool ghost = false; // kept for cycle detection until RenderGraph confirms deletion

#if RN_AUDIO_API_TEST
    size_t test_node_identifier__ = 0;
#endif

    /// Destructor tears down all edges touching this node.
    ~ControlVertex();
    ControlVertex() = default;
    DELETE_COPY_AND_MOVE(ControlVertex);
  };

  // ── Lifecycle ───────────────────────────────────────────────────────────

  ControlGraph();
  ~ControlGraph();

  ControlGraph(const ControlGraph &) = delete;
  ControlGraph &operator=(const ControlGraph &) = delete;

  ControlGraph(ControlGraph &&other) noexcept;
  ControlGraph &operator=(ControlGraph &&other) noexcept;

  // ── Public API ──────────────────────────────────────────────────────────

  /// @brief Adds a new node to the graph.
  /// @param handle shared handle that bridges ControlGraph ↔ RenderGraph
  /// @return pair of (raw ControlVertex pointer, RenderGraphEvent to replay on RenderGraph)
  std::pair<ControlVertex *, RenderGraphEvent> addNode(std::shared_ptr<NodeHandle> handle);

  /// @brief Removes a node (marks it as ghost, keeps edges for cycle detection).
  /// @return RenderGraphEvent that sets `orphaned = true` on the RenderGraph side.
  Result<RenderGraphEvent, GraphError> removeNode(ControlVertex *node);

  /// @brief Adds a directed edge from → to. Rejects duplicates and every cycle
  /// that runs through no cycle breaker.
  /// @return RenderGraphEvent that adds the input on the RenderGraph side.
  Result<RenderGraphEvent, GraphError> addEdge(ControlVertex *from, ControlVertex *to);

  /// @brief Removes a directed edge from → to.
  /// @return RenderGraphEvent that removes the input on the RenderGraph side.
  Result<RenderGraphEvent, GraphError> removeEdge(ControlVertex *from, ControlVertex *to);

  /// @brief Removes all outgoing edges from `from`.
  /// @return single RenderGraphEvent that removes all inputs on the RenderGraph side, or NODE_NOT_FOUND.
  Result<RenderGraphEvent, GraphError> removeAllEdges(ControlVertex *from);

  /// @brief Recomputes channel negotiation starting at `node` (and
  /// cascading downstream toward AudioDestinationNode), without any structural
  /// change. Used when a node's `channelCount` / `channelCountMode` attribute
  /// changes after construction. The returned RenderGraphEvent applies the negotiated
  /// buffer swaps on the audio thread and marks the graph dirty.
  /// @return RenderGraphEvent to replay on RenderGraph, or NODE_NOT_FOUND.
  Result<RenderGraphEvent, GraphError> renegotiateNodeChannels(ControlVertex *node);

  /// @brief Current number of live (non-ghost) edges.
  [[nodiscard]] size_t edgeCount() const;

  /// @brief Current number of nodes (including ghosts).
  [[nodiscard]] size_t nodeCount() const;

  /// @brief The vertex holding `handle`, ghost or not, or nullptr once it is collected.
  /// @note The vertex stays valid while the caller holds `handle`: collection waits until the
  /// vertex holds its handle's last reference.
  [[nodiscard]] ControlVertex *vertexOf(const NodeHandle &handle) const;

 private:
  std::vector<ControlVertex *> nodes;
  /// Guards access to `nodes` and the per-node adjacency mutated by the
  /// public API (inputs/outputs/ghost). Public API methods do not call one
  /// another while holding the lock, so a plain mutex is sufficient.
  mutable std::mutex nodesMutex_;
  size_t edgeCount_ = 0;
  size_t last_term = 0;          // monotonic counter for traversal freshness
  size_t channelLayoutTerm_ = 0; // monotonic counter for channel negotiation passes

  /// @brief DFS reachability check (traverses ghosts too).
  /// @param throughCycleBreakers when false, only paths that visit no cycle
  /// breaker count, `start` and `end` included.
  /// @note JS Thread only
  bool hasPath(ControlVertex *start, ControlVertex *end, bool throughCycleBreakers);

  /// Nodes whose `GraphObject::breaksCycle_` changed, with the new value.
  using CycleBreakerUpdates = std::vector<std::pair<std::shared_ptr<NodeHandle>, bool>>;

  /// @brief Recomputes which nodes break a cycle: the ones that can and that
  /// lie on one. Call after every edge change and apply the result in that
  /// change's event, so RenderGraph never sees new edges with old values.
  /// @return the nodes whose value changed.
  /// @note JS Thread only
  std::unique_ptr<CycleBreakerUpdates> markCycleBreakers();

  /// @brief Writes `updates` into the graph objects.
  /// @note Audio Thread only
  static void applyCycleBreakerUpdates(const CycleBreakerUpdates &updates);

  /// @brief Scans ghost nodes and deletes those whose handle has
  /// `use_count() == 1`, meaning RenderGraph has released its reference.
  void collectDisposedNodes();

  friend class Graph;
  friend class TestGraphUtils;
  friend class ControlGraphTest;
  friend class GraphCycleDebugTest;
};

} // namespace audioapi::graph
