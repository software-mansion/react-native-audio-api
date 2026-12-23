#include <audioapi/core/graph/ControlNode.h>

#include <memory>
#include <utility>

namespace audioapi::graph {

ControlNode::ControlNode(std::shared_ptr<Graph> graph, std::unique_ptr<GraphObject> graphObject)
    : graph_(std::move(graph)), node_(graph_->addNode(std::move(graphObject))) {}

ControlNode::~ControlNode() {
  if (graph_ && (node_ != nullptr)) {
    graph_->collectDisposedNodes();
    (void)graph_->removeNode(node_);
    node_ = nullptr;
  }
}

ControlNode::ControlNode(ControlNode &&other) noexcept
    : graph_(std::move(other.graph_)), node_(other.node_) {
  other.node_ = nullptr;
}

ControlNode &ControlNode::operator=(ControlNode &&other) noexcept {
  if (this != &other) {
    if (graph_ && (node_ != nullptr)) {
      (void)graph_->removeNode(node_);
    }
    graph_ = std::move(other.graph_);
    node_ = other.node_;
    other.node_ = nullptr;
  }
  return *this;
}

auto ControlNode::connect(ControlNode &other) -> Result<NoneType, GraphError> {
  return graph_->addEdge(node_, other.node_);
}

auto ControlNode::disconnect(ControlNode &other) -> Result<NoneType, GraphError> {
  return graph_->removeEdge(node_, other.node_);
}

auto ControlNode::disconnect() -> Result<NoneType, GraphError> {
  return graph_->removeAllEdges(node_);
}

auto ControlNode::renegotiate() -> Result<NoneType, GraphError> {
  return graph_->renegotiateNodeChannels(node_);
}

ControlNode::ControlVertex *ControlNode::rawNode() const {
  return node_;
}

const std::shared_ptr<Graph> &ControlNode::graph() const {
  return graph_;
}

} // namespace audioapi::graph
