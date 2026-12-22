#pragma once

#include <audioapi/core/graph/Graph.h>
#include <audioapi/core/graph/GraphObject.h>
#include <audioapi/utils/Result.hpp>

#include <concepts>
#include <memory>
#include <utility>

namespace audioapi::graph {

/// @brief RAII base class for control-side nodes.
///
/// Holds a `shared_ptr<Graph>` to keep the graph alive and owns a
/// `ControlGraph::ControlVertex*` managed by that graph. On construction the node is
/// registered in the graph (and an event is sent to RenderGraph); on
/// destruction the node is removed (scheduling orphan-marking on RenderGraph).
///
/// Host objects that represent audio processing nodes should publicly inherit
/// from ControlNode and pass their payload (GraphObject-derived object) to the
/// constructor. `connect` / `disconnect` provide edge management.
///
/// @note ControlNode intentionally does NOT prevent cycles — callers must handle
/// the error returned by `connect()`.
///
/// ## Example usage:
/// ```cpp
/// class MyGainNode : public ControlNode {
///  public:
///   MyGainNode(std::shared_ptr<Graph> g,
///              std::unique_ptr<AudioNode> impl)
///       : ControlNode(std::move(g), std::move(impl)) {}
/// };
///
/// auto gain = std::make_unique<MyGainNode>(graph, std::move(gainImpl));
/// gain->connect(*destination);
/// gain.reset(); // destructor removes the node from the graph
/// ```
class ControlNode {
 public:
  using ControlVertex = ControlGraph::ControlVertex;
  using GraphError = ControlGraph::GraphError;

  /// @brief Constructs a ControlNode, adding it to the graph.
  /// @param graph shared ownership of the Graph — prevents the graph from
  ///              being destroyed while any ControlNode still references it
  /// @param graphObject the payload (ownership transferred through to
  ///                    RenderGraph via NodeHandle)
  explicit ControlNode(
      std::shared_ptr<Graph> graph,
      std::unique_ptr<GraphObject> graphObject = nullptr);

  template <typename TObject>
    requires std::derived_from<TObject, GraphObject>
  explicit ControlNode(std::shared_ptr<Graph> graph, std::unique_ptr<TObject> graphObject)
      : ControlNode(std::move(graph), std::unique_ptr<GraphObject>(std::move(graphObject))) {}

  /// @brief Destructor removes the node from the graph.
  /// This marks the node as a ghost in ControlGraph, and schedules an event
  /// that sets `orphaned = true` on the RenderGraph side.
  virtual ~ControlNode();

  // Non-copyable (unique graph node identity)
  ControlNode(const ControlNode &) = delete;
  ControlNode &operator=(const ControlNode &) = delete;

  // Movable
  ControlNode(ControlNode &&other) noexcept;
  ControlNode &operator=(ControlNode &&other) noexcept;

  /// @brief Connects this node's output to another node's input (this → other).
  /// @return Ok on success, Err on cycle / duplicate / not-found
  Result<NoneType, GraphError> connect(ControlNode &other);

  /// @brief Disconnects this node's output from another node's input.
  /// @return Ok on success, Err on not-found
  Result<NoneType, GraphError> disconnect(ControlNode &other);

  /// @brief Disconnects all this node's outputs.
  /// @return Ok on success, Err on not-found
  Result<NoneType, GraphError> disconnect();

  /// @brief Recomputes channel negotiation for this node (cascading
  /// downstream) after a `channelCount` / `channelCountMode` change.
  /// @return Ok on success, Err on not-found
  Result<NoneType, GraphError> renegotiate();

  /// @brief Returns the raw ControlGraph::ControlVertex pointer (for advanced usage / testing).
  [[nodiscard]] ControlVertex *rawNode() const;

  /// @brief Returns the Graph this node belongs to.
  [[nodiscard]] const std::shared_ptr<Graph> &graph() const;

 protected:
  std::shared_ptr<Graph> graph_;
  ControlVertex *node_ = nullptr;
};

} // namespace audioapi::graph
