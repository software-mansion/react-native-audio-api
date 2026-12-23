#pragma once

#include <audioapi/core/graph/GraphObject.h>

#include <cstdint>
#include <memory>

namespace audioapi::graph {

/// @brief Shared handle bridging ControlGraph and RenderGraph.
///
/// A single heap allocation stores both the payload node and the mutable
/// index into RenderGraph's flat vector. RenderGraph assigns the index in
/// addNode() and updates it during compaction and topological sort.
///
/// Ownership model (shared_ptr):
/// - Created on the main thread via std::make_shared.
/// - A shared_ptr is stored in both ControlGraph::ControlVertex and RenderGraph::Vertex.
/// - When a control node is removed, ControlGraph marks it as a ghost and keeps
///   its shared_ptr. The RenderGraph event sets orphaned = true.
/// - When RenderGraph compacts out an orphaned node it releases its shared_ptr
///   (refcount 2 → 1). ControlGraph detects use_count() == 1 and destroys the
///   ghost + payload on the main thread.
///
/// The position is private to RenderGraph: only the audio thread may read it,
/// through `RenderGraph::operator[](const NodeHandle &)` or `RenderGraph::indexOf`,
/// because every toposort and compaction rewrites it.
struct NodeHandle {
  std::unique_ptr<GraphObject> audioNode; // payload graph object (may be null in tests)

  explicit NodeHandle(std::unique_ptr<GraphObject> audioNode);

 private:
  friend class RenderGraph;
  std::uint32_t index_ = 0; // current position in RenderGraph::nodes
};

} // namespace audioapi::graph
