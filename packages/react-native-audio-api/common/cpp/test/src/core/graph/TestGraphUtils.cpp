#include "TestGraphUtils.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace audioapi::graph {

namespace {

class BasicAudioNode : public audioapi::AudioNode {
 public:
  BasicAudioNode(
      const std::shared_ptr<audioapi::BaseAudioContext> &context,
      const audioapi::AudioNodeOptions &options)
      : AudioNode(context->getSampleRate(), options) {}

  void processNode(const RenderQuantum & /*quantum*/) override {}
};

} // namespace

std::pair<RenderGraph, ControlGraph> TestGraphUtils::createTestGraph(
    std::vector<std::vector<size_t>> adjacencyList) {
  ControlGraph controlGraph = makeFromAdjacencyList(adjacencyList);
  RenderGraph renderGraph = createRenderGraphFromControlGraph(controlGraph);
  return {std::move(renderGraph), std::move(controlGraph)};
}

std::vector<std::vector<size_t>> TestGraphUtils::convertRenderGraphToAdjacencyList(
    const RenderGraph &renderGraph) {
  std::vector<std::vector<size_t>> adjacencyList;
  if (renderGraph.size() == 0) {
    return {};
  }

  size_t maxId = 0;
  for (uint32_t i = 0; i < renderGraph.size(); i++) {
    maxId = std::max(renderGraph[i].test_node_identifier__, maxId);
  }

  adjacencyList.resize(maxId + 1);

  for (uint32_t i = 0; i < renderGraph.size(); i++) {
    const auto &node = renderGraph[i];
    size_t nodeId = node.test_node_identifier__;

    for (uint32_t inputIdx : renderGraph.pool().view(node.input_head)) {
      if (inputIdx < renderGraph.size()) {
        size_t inputId = renderGraph[inputIdx].test_node_identifier__;
        adjacencyList[inputId].push_back(nodeId);
      }
    }
  }

  for (auto &adj : adjacencyList) {
    std::sort(adj.begin(), adj.end());
  }

  return adjacencyList;
}

std::vector<std::vector<size_t>> TestGraphUtils::convertControlGraphToAdjacencyList(
    const ControlGraph &controlGraph) {
  std::vector<std::vector<size_t>> adjacencyList;
  if (controlGraph.nodes.empty()) {
    return {};
  }

  size_t maxId = 0;
  for (auto *n : controlGraph.nodes) {
    maxId = std::max(n->test_node_identifier__, maxId);
  }

  adjacencyList.resize(maxId + 1);

  for (auto *n : controlGraph.nodes) {
    size_t nodeId = n->test_node_identifier__;
    for (ControlGraph::ControlVertex *output : n->outputs) {
      if (output) {
        adjacencyList[nodeId].push_back(output->test_node_identifier__);
      }
    }
    std::sort(adjacencyList[nodeId].begin(), adjacencyList[nodeId].end());
  }

  return adjacencyList;
}

ControlGraph TestGraphUtils::makeFromAdjacencyList(
    const std::vector<std::vector<size_t>> &adjacencyList) {
  ControlGraph graph;
  std::vector<ControlGraph::ControlVertex *> nodesVec;
  nodesVec.reserve(adjacencyList.size());

  for (size_t i = 0; i < adjacencyList.size(); ++i) {
    auto audioNode = std::make_unique<BasicAudioNode>(getGraphTestContext(), AudioNodeOptions());
    auto handle = std::make_shared<NodeHandle>(std::move(audioNode));
    auto *node = new ControlGraph::ControlVertex();
    node->handle = handle;
    node->test_node_identifier__ = i;
    nodesVec.push_back(node);
    graph.nodes.push_back(node);
  }

  for (size_t fromIndex = 0; fromIndex < adjacencyList.size(); ++fromIndex) {
    for (size_t toIndex : adjacencyList[fromIndex]) {
      if (fromIndex < nodesVec.size() && toIndex < nodesVec.size()) {
        ControlGraph::ControlVertex *fromNode = nodesVec[fromIndex];
        ControlGraph::ControlVertex *toNode = nodesVec[toIndex];
        fromNode->outputs.push_back(toNode);
        toNode->inputs.push_back(fromNode);
      }
    }
  }

  graph.last_term = 1;
  return graph;
}

RenderGraph TestGraphUtils::createRenderGraphFromControlGraph(const ControlGraph &controlGraph) {
  RenderGraph renderGraph;
  if (controlGraph.nodes.empty()) {
    return renderGraph;
  }

  for (auto *n : controlGraph.nodes) {
    renderGraph.addNode(n->handle);
  }

  for (auto *n : controlGraph.nodes) {
    uint32_t idx = renderGraph.indexOf(*n->handle);
    renderGraph[idx].test_node_identifier__ = n->test_node_identifier__;

    renderGraph.pool().freeAll(renderGraph[idx].input_head);
    for (ControlGraph::ControlVertex *input : n->inputs) {
      renderGraph.pool().push(renderGraph[idx].input_head, renderGraph.indexOf(*input->handle));
    }
  }

  renderGraph.markDirty();
  return renderGraph;
}

} // namespace audioapi::graph
