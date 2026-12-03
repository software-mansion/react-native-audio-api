#include <audioapi/core/AudioContext.h>
#include <audioapi/core/AudioNode.h>
#include <audioapi/core/analysis/AnalyserNode.h>
#include <audioapi/core/types/ChannelCountMode.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/graph/GraphObject.h>
#include <audioapi/core/utils/graph/HostGraph.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <algorithm>

#include <cassert>
#include <cstddef>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

namespace audioapi::utils::graph {

namespace {

// Channel-layout vocabulary in this codebase:
//   downstream — away from AudioDestinationNode (toward sources); node->inputs
//   upstream   — toward AudioDestinationNode; node->outputs

bool canBreakCycle(const HostGraph::HostVertex *node) {
  return node->handle != nullptr && node->handle->audioNode != nullptr &&
      node->handle->audioNode->canBreakCycle();
}

/// @brief Returns the AudioNode associated with `node`, or nullptr if the
/// node has no audio payload (e.g. the lightweight `graph->addNode()` used
/// in tests that exercise topology only).
inline audioapi::AudioNode *audioNodeOf(const HostGraph::HostVertex *node) {
  if (node == nullptr || node->handle == nullptr || node->handle->audioNode == nullptr) {
    return nullptr;
  }
  return node->handle->audioNode->asAudioNode();
}

/// @brief Width `node` will emit toward AudioDestinationNode once every
/// queued swap has landed: a fixed override (StereoPanner's stereo output, a
/// source's declared width) or else the width of its pending negotiated
/// buffer. 0 for payloads without an AudioNode (e.g. BridgeNode).
size_t pendingOutputChannelNumber(const HostGraph::HostVertex *node) {
  auto *audio = audioNodeOf(node);
  if (audio == nullptr) {
    return 0;
  }
  return audio->getOutputChannelNumber().value_or(node->pendingChannelCount);
}

/// @brief True when `node` is a source: it has no inputs to mix, so it owns
/// its output buffer and swaps it together with the content that defines its
/// width (f.e. AudioBufferSourceNode's buffer number of channels).
bool ownsOutputBuffer(const HostGraph::HostVertex *node) {
  auto *audio = audioNodeOf(node);
  return audio != nullptr && audio->getNumberOfInputs() == 0;
}

/// @brief Computes the spec's `computedNumberOfChannels` for `node`: the width
/// its inputs (`node->inputs`) are mixed to, which is also the width of its
/// negotiated buffer. Follows the Web Audio rules for `channelCountMode`:
///   - EXPLICIT     -> `channelCount` attribute (inputs ignored)
///   - MAX          -> max over inputs' output channel numbers
///   - CLAMPED_MAX  -> min(channelCount attribute, max over inputs')
///
/// When there are no inputs the node keeps its own `channelCount` attribute
/// (matches the shape the buffer already had at construction time).
size_t computeNumberOfChannels(const HostGraph::HostVertex *node) {
  auto *audio = audioNodeOf(node);
  if (audio == nullptr) {
    return 0;
  }

  const auto channelCount = audio->getChannelCount();
  const auto mode = audio->getChannelCountMode();

  if (mode == audioapi::ChannelCountMode::EXPLICIT || node->inputs.empty()) {
    return channelCount;
  }

  size_t maxInputChannels = 0;
  for (const HostGraph::HostVertex *input : node->inputs) {
    maxInputChannels = std::max(pendingOutputChannelNumber(input), maxInputChannels);
  }

  if (maxInputChannels == 0) {
    return channelCount;
  }

  if (mode == audioapi::ChannelCountMode::CLAMPED_MAX) {
    return std::min(channelCount, maxInputChannels);
  }
  return maxInputChannels;
}

/// @brief Whether `node` mixes its inputs into a negotiated buffer. Sources own
/// their output buffer and nodes without an audio payload have none.
bool isNegotiated(const HostGraph::HostVertex *node) {
  return audioNodeOf(node) != nullptr && !ownsOutputBuffer(node);
}

/// @brief Records `computedNumberOfChannels` as `node`'s pending width.
/// @return whether the pending width changed.
bool updatePendingChannelCount(HostGraph::HostVertex *node, size_t computedNumberOfChannels) {
  if (computedNumberOfChannels == 0 || node->pendingChannelCount == computedNumberOfChannels) {
    return false;
  }
  node->pendingChannelCount = computedNumberOfChannels;
  return true;
}

struct ChannelNegotiation {
  HostGraph::HostVertex *node = nullptr;
  std::shared_ptr<audioapi::DSPAudioBuffer> buffer;
  /// What `AudioNode::buildNegotiatedStorage` returned, null for most nodes.
  std::shared_ptr<audioapi::AudioBuffer> storage;
};

using NegotiationBatch = std::vector<ChannelNegotiation>;

/// @brief Allocates, on the host thread, everything `node` needs to work at its
/// pending width.
ChannelNegotiation buildNegotiation(HostGraph::HostVertex *node) {
  auto *audio = audioNodeOf(node);
  const size_t numberOfChannels = node->pendingChannelCount;
  return {
      .node = node,
      .buffer = std::make_shared<audioapi::DSPAudioBuffer>(
          audioapi::RENDER_QUANTUM_SIZE,
          static_cast<int>(numberOfChannels),
          audio->getContextSampleRate()),
      .storage = audio->buildNegotiatedStorage(numberOfChannels),
  };
}

/// @brief Appends `node` (one whose inputs or channel attributes changed, f.e.
/// the connect `to` node) and every node further upstream (toward
/// AudioDestinationNode via `node->outputs`) to `postOrder`, each one after
/// every node it feeds.
void collectAffectedPostOrder(
    HostGraph::HostVertex *node,
    size_t term,
    std::vector<HostGraph::HostVertex *> &postOrder) {
  if (node == nullptr || !node->channelLayoutTraversal.visit(term)) {
    return;
  }

  for (HostGraph::HostVertex *upstream : node->outputs) {
    collectAffectedPostOrder(upstream, term, postOrder);
  }
  postOrder.push_back(node);
}

// clang-tidy does not search deep enough to find the usage of this fun
// NOLINTNEXTLINE
void applyChannelNegotiations(
    const NegotiationBatch &negotiations,
    Disposer<audioapi::DISPOSER_PAYLOAD_SIZE> &disposer) {
  for (const ChannelNegotiation &negotiation : negotiations) {
    auto *audio = audioNodeOf(negotiation.node);
    if (audio == nullptr) {
      continue;
    }
    auto oldBuffer = audio->getNegotiatedBuffer();
    audio->setNegotiatedBuffer(negotiation.buffer);
    if (oldBuffer) {
      disposer.dispose(std::move(oldBuffer));
    }
    if (negotiation.storage) {
      disposer.dispose(audio->exchangeNegotiatedStorage(negotiation.storage));
    }
  }
}

/// @brief Builds a fresh negotiation batch by cascading upstream (toward
/// AudioDestinationNode) from each node in `changedNodes`: the nodes whose
/// inputs or channel attributes just changed. They all share the same `term`,
/// so a node reachable from several of them is negotiated once per pass.
std::unique_ptr<NegotiationBatch> collectNegotiations(
    size_t term,
    std::span<HostGraph::HostVertex *const> changedNodes) {
  std::vector<HostGraph::HostVertex *> postOrder;
  for (HostGraph::HostVertex *changedNode : changedNodes) {
    collectAffectedPostOrder(changedNode, term, postOrder);
  }

  std::vector<size_t> widthsBefore;
  widthsBefore.reserve(postOrder.size());
  for (const HostGraph::HostVertex *node : postOrder) {
    widthsBefore.push_back(node->pendingChannelCount);
  }

  // Reversed post-order is topological: a node reads its inputs' pending
  // widths only after every input this pass renegotiates has been updated,
  // whichever order the cascade reached them in (f.e. a triangle). A feedback
  // loop has no topological order, so one of its nodes reads an input before
  // this pass updates it; repeat until the loop's widths stop changing. The
  // cap of one pass per node only guards against a loop that never settles.
  const bool hasFeedbackLoop = std::ranges::any_of(postOrder, canBreakCycle);
  for (size_t pass = 0; pass < postOrder.size(); ++pass) {
    bool changed = false;
    for (HostGraph::HostVertex *node : std::views::reverse(postOrder)) {
      if (isNegotiated(node)) {
        changed |= updatePendingChannelCount(node, computeNumberOfChannels(node));
      }
    }
    if (!changed || !hasFeedbackLoop) {
      break;
    }
  }

  auto negotiations = std::make_unique<NegotiationBatch>();
  for (size_t i = 0; i < postOrder.size(); ++i) {
    if (postOrder[i]->pendingChannelCount != widthsBefore[i]) {
      negotiations->push_back(buildNegotiation(postOrder[i]));
    }
  }
  return negotiations;
}

/// @brief Single-node convenience overload.
std::unique_ptr<NegotiationBatch> collectNegotiations(
    size_t term,
    HostGraph::HostVertex *changedNode) {
  return collectNegotiations(term, std::span<HostGraph::HostVertex *const>(&changedNode, 1));
}

} // namespace

// =========================================================================
// Implementation
// =========================================================================

bool HostGraph::TraversalState::visit(size_t currentTerm) {
  if (term == currentTerm) {
    return false;
  }
  term = currentTerm;
  return true;
}

HostGraph::HostVertex::~HostVertex() {
  for (HostVertex *input : inputs) {
    auto &outs = input->outputs;
    outs.erase(std::ranges::remove(outs, this).begin(), outs.end());
  }
  for (HostVertex *output : outputs) {
    auto &inps = output->inputs;
    inps.erase(std::ranges::remove(inps, this).begin(), inps.end());
  }
}

HostGraph::HostGraph() = default;

HostGraph::~HostGraph() {
  std::scoped_lock lock(nodesMutex_);
  for (HostVertex *n : nodes) {
    delete n;
  }
  nodes.clear();
}

HostGraph::HostGraph(HostGraph &&other) noexcept
    : nodes(std::move(other.nodes)),
      edgeCount_(other.edgeCount_),
      last_term(other.last_term),
      channelLayoutTerm_(other.channelLayoutTerm_) {
  other.edgeCount_ = 0;
  other.last_term = 0;
  other.channelLayoutTerm_ = 0;
}

auto HostGraph::operator=(HostGraph &&other) noexcept -> HostGraph & {
  if (this != &other) {
    std::scoped_lock lock(nodesMutex_, other.nodesMutex_);
    for (HostVertex *n : nodes) {
      delete n;
    }
    nodes = std::move(other.nodes);
    edgeCount_ = other.edgeCount_;
    last_term = other.last_term;
    channelLayoutTerm_ = other.channelLayoutTerm_;
    other.edgeCount_ = 0;
    other.last_term = 0;
    other.channelLayoutTerm_ = 0;
  }
  return *this;
}

auto HostGraph::addNode(std::shared_ptr<NodeHandle> handle) -> std::pair<HostVertex *, AGEvent> {
  std::scoped_lock lock(nodesMutex_);
  HostVertex *newNode = new HostVertex();
  newNode->handle = handle;
  // AudioGraph learns about the node only from the event below, so the audio
  // thread cannot be swapping this buffer yet.
  if (auto *audio = audioNodeOf(newNode)) {
    if (auto negotiatedBuffer = audio->getNegotiatedBuffer()) {
      newNode->pendingChannelCount = negotiatedBuffer->getNumberOfChannels();
    }
  }
  nodes.push_back(newNode);

  auto event = [h = std::move(handle)](auto &graph, auto &) mutable {
    graph.addNode(std::move(h));
  };

  return {newNode, std::move(event)};
}

auto HostGraph::removeNode(HostVertex *node) -> Result<AGEvent, GraphError> {
  std::scoped_lock lock(nodesMutex_);
  auto it = std::ranges::find(nodes, node);
  if (it == nodes.end()) {
    return Err(GraphError::NODE_NOT_FOUND);
  }

  node->ghost = true;

  return Ok([h = node->handle](AudioGraph &graph, auto &) mutable { graph[*h].orphaned = true; });
}

auto HostGraph::addEdge(HostVertex *from, HostVertex *to) -> Result<AGEvent, GraphError> {
  std::scoped_lock lock(nodesMutex_);
  if (std::ranges::find(nodes, from) == nodes.end() ||
      std::ranges::find(nodes, to) == nodes.end()) {
    return Err(GraphError::NODE_NOT_FOUND);
  }
  if (from->ghost || to->ghost) {
    return Err(GraphError::NODE_NOT_FOUND);
  }

  for (HostVertex *out : from->outputs) {
    if (out == to) {
      return Err(GraphError::EDGE_ALREADY_EXISTS);
    }
  }

  if (hasPath(to, from, /*throughCycleBreakers=*/false)) {
    return Err(GraphError::CYCLE_DETECTED);
  }

  // `connect()` rejects a source as destination, so only the bridge of one of
  // its AudioParams (no audio payload) reaches it, to order the param before
  // its owner.
  assert(!ownsOutputBuffer(to) || audioNodeOf(from) == nullptr);

  from->outputs.push_back(to);
  to->inputs.push_back(from);
  edgeCount_++;

  // Reserve the destination's input-scratch capacity off the audio thread.
  // `inputBuffers_` is audio-thread-only, so we allocate a replacement here and
  // swap it in from the AGEvent instead of mutating the live vector (which
  // `process()` reads concurrently on the audio thread — a data race).
  auto reservedInputs = std::make_unique<std::vector<const audioapi::DSPAudioBuffer *>>();
  reservedInputs->reserve(to->inputs.size());

  // Channel negotiation: computed + allocated on the host thread,
  // applied on the audio thread by the AGEvent below. Cascade upstream
  // (toward AudioDestinationNode) so late downstream connects still propagate.
  auto negotiations = collectNegotiations(++channelLayoutTerm_, to);
  auto cycleBreakers = markCycleBreakers();

  return Ok([hTo = to->handle,
             hFrom = from->handle,
             negotiations = std::move(negotiations),
             reservedInputs = std::move(reservedInputs),
             cycleBreakers = std::move(cycleBreakers)](AudioGraph &graph, auto &disposer) mutable {
    auto *toNode = hTo->audioNode.get();
    applyChannelNegotiations(*negotiations, disposer);
    graph.pool().push(graph[*hTo].input_head, graph.indexOf(*hFrom));
    applyCycleBreakerUpdates(*cycleBreakers);

    disposer.dispose(std::move(cycleBreakers));
    disposer.dispose(std::move(negotiations));
    disposer.dispose(toNode->exchangeInputScratch(std::move(*reservedInputs)));
    disposer.dispose(std::move(reservedInputs));
    graph.markDirty();
  });
}

auto HostGraph::removeEdge(HostVertex *from, HostVertex *to) -> Result<AGEvent, GraphError> {
  std::scoped_lock lock(nodesMutex_);
  if (std::ranges::find(nodes, from) == nodes.end() ||
      std::ranges::find(nodes, to) == nodes.end()) {
    return Err(GraphError::NODE_NOT_FOUND);
  }
  if (from->ghost || to->ghost) {
    return Err(GraphError::NODE_NOT_FOUND);
  }

  auto itOut = std::ranges::find(from->outputs, to);
  if (itOut == from->outputs.end()) {
    return Err(GraphError::EDGE_NOT_FOUND);
  }

  auto itIn = std::ranges::find(to->inputs, from);
  if (itIn != to->inputs.end()) {
    to->inputs.erase(itIn);
  }
  from->outputs.erase(itOut);
  edgeCount_--;

  // Channel negotiation: computed + allocated on the host thread,
  // applied on the audio thread by the AGEvent below. Cascade upstream
  // (toward AudioDestinationNode) so disconnects still propagate.
  auto negotiations = collectNegotiations(++channelLayoutTerm_, to);
  auto cycleBreakers = markCycleBreakers();

  return Ok([hFrom = from->handle,
             hTo = to->handle,
             negotiations = std::move(negotiations),
             cycleBreakers = std::move(cycleBreakers)](AudioGraph &graph, auto &disposer) mutable {
    applyChannelNegotiations(*negotiations, disposer);
    disposer.dispose(std::move(negotiations));
    graph.pool().remove(graph[*hTo].input_head, graph.indexOf(*hFrom));
    applyCycleBreakerUpdates(*cycleBreakers);
    disposer.dispose(std::move(cycleBreakers));
    graph.markDirty();
  });
}

auto HostGraph::removeAllEdges(HostVertex *from) -> Result<AGEvent, GraphError> {
  std::scoped_lock lock(nodesMutex_);
  if (std::ranges::find(nodes, from) == nodes.end() || from->ghost) {
    return Err(GraphError::NODE_NOT_FOUND);
  }

  auto formerOutputs = std::vector<HostVertex *>();
  formerOutputs.reserve(from->outputs.size());

  for (HostVertex *to : from->outputs) {
    auto itIn = std::ranges::find(to->inputs, from);
    if (itIn != to->inputs.end()) {
      to->inputs.erase(itIn);
    }
    edgeCount_--;
    formerOutputs.push_back(to);
  }
  from->outputs.clear();

  // Channel negotiation: computed + allocated on the host thread,
  // applied on the audio thread by the AGEvent below. Cascade upstream from
  // each former output (toward AudioDestinationNode) so every downstream node
  // that lost this input re-derives its layout.
  auto negotiations = collectNegotiations(++channelLayoutTerm_, formerOutputs);
  auto cycleBreakers = markCycleBreakers();

  auto formerOutputHandles = std::vector<std::shared_ptr<NodeHandle>>();
  formerOutputHandles.reserve(from->outputs.size());
  std::ranges::for_each(formerOutputs, [&formerOutputHandles](const auto *to) {
    formerOutputHandles.push_back(to->handle);
  });

  return Ok([hFrom = from->handle,
             formerOutputHandles = std::move(formerOutputHandles),
             negotiations = std::move(negotiations),
             cycleBreakers = std::move(cycleBreakers)](AudioGraph &graph, auto &disposer) mutable {
    applyChannelNegotiations(*negotiations, disposer);
    disposer.dispose(std::move(negotiations));
    for (const auto &hTo : formerOutputHandles) {
      graph.pool().remove(graph[*hTo].input_head, graph.indexOf(*hFrom));
    }
    applyCycleBreakerUpdates(*cycleBreakers);
    disposer.dispose(std::move(cycleBreakers));
    graph.markDirty();
    // Off the audio thread, so these handle releases never run here.
    disposer.dispose(std::move(formerOutputHandles));
  });
}

auto HostGraph::renegotiateNodeChannels(HostVertex *node) -> Result<AGEvent, GraphError> {
  std::scoped_lock lock(nodesMutex_);
  if (node == nullptr || std::ranges::find(nodes, node) == nodes.end()) {
    return Err(GraphError::NODE_NOT_FOUND);
  }
  if (node->ghost) {
    return Err(GraphError::NODE_NOT_FOUND);
  }

  // Recompute channel layouts for this node and everything upstream. A source
  // owns its output buffer, so only its consumers have anything to renegotiate.
  auto negotiations = ownsOutputBuffer(node)
      ? collectNegotiations(++channelLayoutTerm_, node->outputs)
      : collectNegotiations(++channelLayoutTerm_, node);

  return Ok([negotiations = std::move(negotiations)](AudioGraph &graph, auto &disposer) mutable {
    applyChannelNegotiations(*negotiations, disposer);
    disposer.dispose(std::move(negotiations));
    graph.markDirty();
  });
}

bool HostGraph::hasPath(HostVertex *start, HostVertex *end, bool throughCycleBreakers) {
  auto mayVisit = [throughCycleBreakers](const HostVertex *node) {
    return throughCycleBreakers || !canBreakCycle(node);
  };
  if (!mayVisit(start)) {
    return false;
  }
  if (start == end) {
    return true;
  }

  last_term++;
  size_t term = last_term;

  std::vector<HostVertex *> stack;
  stack.push_back(start);
  start->traversalState.term = term;

  while (!stack.empty()) {
    HostVertex *curr = stack.back();
    stack.pop_back();

    if (curr == end) {
      return true;
    }

    for (HostVertex *out : curr->outputs) {
      if (mayVisit(out) && out->traversalState.visit(term)) {
        stack.push_back(out);
      }
    }
  }
  return false;
}

auto HostGraph::markCycleBreakers() -> std::unique_ptr<CycleBreakerUpdates> {
  auto updates = std::make_unique<CycleBreakerUpdates>();
  for (HostVertex *node : nodes) {
    if (!canBreakCycle(node)) {
      continue;
    }
    // basically only delay nodes here
    const bool breaksCycle = std::ranges::any_of(node->outputs, [&](HostVertex *output) {
      return hasPath(output, node, /*throughCycleBreakers=*/true);
    });
    if (breaksCycle == node->breaksCycle) {
      continue;
    }
    node->breaksCycle = breaksCycle;
    updates->emplace_back(node->handle, breaksCycle);
  }
  return updates;
}

void HostGraph::applyCycleBreakerUpdates(const CycleBreakerUpdates &updates) {
  for (const auto &[handle, breaksCycle] : updates) {
    handle->audioNode->breaksCycle_ = breaksCycle;
  }
}

size_t HostGraph::edgeCount() const {
  std::scoped_lock lock(nodesMutex_);
  return edgeCount_;
}

size_t HostGraph::nodeCount() const {
  std::scoped_lock lock(nodesMutex_);
  return nodes.size();
}

auto HostGraph::vertexOf(const NodeHandle &handle) const -> HostVertex * {
  std::scoped_lock lock(nodesMutex_);
  const auto it =
      std::ranges::find(nodes, &handle, [](const HostVertex *node) { return node->handle.get(); });
  return it == nodes.end() ? nullptr : *it;
}

void HostGraph::collectDisposedNodes() {
  std::scoped_lock lock(nodesMutex_);
  for (auto it = nodes.begin(); it != nodes.end();) {
    HostVertex *n = *it;
    if (n->ghost && n->handle.use_count() == 1) {
      edgeCount_ -= n->outputs.size();
      *it = nodes.back();
      nodes.pop_back();
      delete n;
    } else {
      ++it;
    }
  }
}

} // namespace audioapi::utils::graph
