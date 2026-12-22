#include <audioapi/core/graph/Graph.h>
#include <audioapi/core/graph/NodeHandle.h>

#include <memory>
#include <utility>

namespace audioapi::graph {

Graph::Graph(
    size_t eventQueueCapacity,
    std::uint32_t initialNodeCapacity,
    std::uint32_t initialEdgeCapacity)
    : disposer_(
          std::make_unique<DisposerImpl<audioapi::DISPOSER_PAYLOAD_SIZE>>(eventQueueCapacity)),
      poolCapacity_(initialEdgeCapacity),
      nodeCapacity_(initialNodeCapacity) {
  using namespace audioapi::spsc;

  auto [es, er] =
      channel<RenderGraphEvent, EVENT_OVERFLOW_STRATEGY, EVENT_WAIT_STRATEGY>(eventQueueCapacity);
  eventSender_ = std::move(es);
  eventReceiver_ = std::move(er);

  auto [gs, gr] =
      channel<OrphanEnvelope, EVENT_OVERFLOW_STRATEGY, EVENT_WAIT_STRATEGY>(eventQueueCapacity);
  gcEventSender_ = std::move(gs);
  gcEventReceiver_ = std::move(gr);
  if (nodeCapacity_ > 0) {
    renderGraph.reserveNodes(nodeCapacity_);
  }
  if (poolCapacity_ > 0) {
    renderGraph.pool().grow(poolCapacity_);
  }
}

void Graph::processEvents() {
  std::atomic_thread_fence(std::memory_order_acquire);
  using audioapi::spsc::ResponseStatus;

  auto drainA = [&] {
    RenderGraphEvent ev;
    while (eventReceiver_.try_receive(ev) == ResponseStatus::SUCCESS) {
      if (ev) {
        ev(renderGraph, *disposer_);
      }
    }
  };

  // Steady-state: drain any A events queued since the last cycle.
  drainA();

  // For every pending orphan on Channel B: ensure Channel A's receive
  // cursor has reached the barrier the GC thread snapshotted at orphan
  // enqueue time. Until that barrier is met, every A event that the
  // orphan happens-after must still be in flight; we drain A again to
  // catch up. Only then do we consume and apply the orphan.
  while (const OrphanEnvelope *front = gcEventReceiver_.try_peek()) {
    if (eventReceiver_.rcvCursor() < front->barrier) {
      drainA();
      if (eventReceiver_.rcvCursor() < front->barrier) {
        // Producer is mid-send on Channel A; the event will arrive
        // imminently. Defer this orphan to the next processEvents()
        // tick rather than burning audio-thread cycles spinning.
        break;
      }
    }
    OrphanEnvelope consumed;
    gcEventReceiver_.try_receive(consumed);
    if (consumed.action) {
      consumed.action(renderGraph, *disposer_);
    }
  }
}

void Graph::process() {
  renderGraph.sortAndCompact();
  renderGraph.settleProcessableState();
}

void Graph::advanceUnpulledNodes(const RenderQuantum &quantum) {
  renderGraph.advanceUnpulledNodes(quantum);
}

Graph::ControlVertex *Graph::addNode(std::unique_ptr<GraphObject> audioNode) {
  // collectDisposedNodes();

  auto handle = std::make_shared<NodeHandle>(std::move(audioNode));
  auto [controlNode, event] = controlGraph.addNode(handle);

  sendNodeGrowIfNeeded();

  eventSender_.send(std::move(event));
  drainProducedEventsIfSelfDraining();
  return controlNode;
}

Graph::Res Graph::removeNode(ControlVertex *node) {
  // collectDisposedNodes();
  // Routed through Channel B: ControlNode destructors (and therefore this
  // call) may fire on the JS runtime's finalizer thread (e.g. Hermes GC).
  // Sending through the dedicated SPSC channel keeps the single-producer
  // invariant for both channels.
  return controlGraph.removeNode(node).map([&](RenderGraphEvent event) {
    // Snapshot Channel A's send cursor *after* the control-side ghost flip
    // performed inside `controlGraph.removeNode`. Any subsequent JS-thread
    // attempt to enqueue an A event referencing this node is guaranteed
    // to see ghost=true (the JS thread re-acquires nodesMutex_ in
    // addEdge/removeEdge and bails out). Therefore every A event that
    // could possibly reference this node lives at index < barrier.
    auto barrier = eventSender_.sendCursor();
    gcEventSender_.send(OrphanEnvelope{.barrier = barrier, .action = std::move(event)});
    drainProducedEventsIfSelfDraining();
    return NoneType{};
  });
}

Graph::Res Graph::addEdge(ControlVertex *from, ControlVertex *to) {
  // collectDisposedNodes();
  return controlGraph.addEdge(from, to).map([&](RenderGraphEvent event) {
    sendPoolGrowIfNeeded();
    eventSender_.send(std::move(event));
    drainProducedEventsIfSelfDraining();
    return NoneType{};
  });
}

Graph::Res Graph::removeEdge(ControlVertex *from, ControlVertex *to) {
  // collectDisposedNodes();
  return controlGraph.removeEdge(from, to).map([&](RenderGraphEvent event) {
    eventSender_.send(std::move(event));
    drainProducedEventsIfSelfDraining();
    return NoneType{};
  });
}

Graph::Res Graph::removeAllEdges(ControlVertex *from) {
  // collectDisposedNodes();
  return controlGraph.removeAllEdges(from).map([&](RenderGraphEvent event) {
    eventSender_.send(std::move(event));
    drainProducedEventsIfSelfDraining();
    return NoneType{};
  });
}

Graph::Res Graph::renegotiateNodeChannels(ControlVertex *node) {
  return controlGraph.renegotiateNodeChannels(node).map([&](RenderGraphEvent event) {
    eventSender_.send(std::move(event));
    drainProducedEventsIfSelfDraining();
    return NoneType{};
  });
}

void Graph::collectDisposedNodes() {
  controlGraph.collectDisposedNodes();
}

void Graph::sendPoolGrowIfNeeded() {
  auto slots = static_cast<std::uint32_t>(controlGraph.edgeCount());
  // slots > poolCapacity_ / 2 || (poolCapacity_ == 0 && slots > 0) left for clarity
  if (slots > poolCapacity_ / 2) {
    std::uint32_t newCap = slots * 2;
    auto buf = std::make_unique<InputPool::Slot[]>(newCap);
    eventSender_.send(
        [buf = std::move(buf), newCap](
            RenderGraph &graph, Disposer<audioapi::DISPOSER_PAYLOAD_SIZE> &disposer) mutable {
          auto *old = graph.pool().adoptBuffer(buf.release(), newCap);
          if (old) {
            disposer.dispose(OwnedSlotBuffer(old));
          }
        });
    poolCapacity_ = newCap;
  }
}

void Graph::sendNodeGrowIfNeeded() {
  auto nodes = static_cast<std::uint32_t>(controlGraph.nodeCount());
  if (nodes > nodeCapacity_) {
    std::uint32_t newCap = nodes * 2;
    auto buf = RenderGraph::makeNodeBuffer(newCap);
    eventSender_.send(
        [buf = std::move(buf)](
            RenderGraph &graph, Disposer<audioapi::DISPOSER_PAYLOAD_SIZE> &disposer) mutable {
          auto old = graph.adoptNodeBuffer(std::move(buf));
          disposer.dispose(std::move(old));
        });
    nodeCapacity_ = newCap;
  }
}

} // namespace audioapi::graph
