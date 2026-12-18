#pragma once

#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/AudioEventPayload.h>
#include <audioapi/events/AudioEventProducer.h>
#include <audioapi/events/EventDispatcher.h>
#include <audioapi/libs/concurrentqueue/concurrentqueue.h>
#include <audioapi/libs/concurrentqueue/lightweightsemaphore.h>
#include <audioapi/utils/Macros.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace audioapi {

/// What a host supplies so its listeners receive events:
/// - `Handler`: the listener type;
/// - `Context`: what a listener is called with on its thread (the runtime, for JS);
/// - `Work`: a copyable callable taking a `Context &`, such as a `std::function`;
/// - `invokeAsync(work)`: queues `work` for the listeners' thread and returns at once. Called from
///   any thread but the audio one, under the event loop's lock, so it must neither block nor run
///   `work` itself. Work must run in the order it was sent, also when two threads send one after
///   the other, and only while its `Context` is alive: otherwise it is dropped;
/// - `call(context, handler, payload)`: calls one listener, on that thread.
template <typename Invoker>
concept EventLoopInvoker = requires(
    Invoker &invoker,
    Invoker::Context &context,
    Invoker::Work work,
    const Invoker::Handler &handler,
    const AudioEventPayload &payload) {
  work(context);
  invoker.invokeAsync(std::move(work));
  Invoker::call(context, handler, payload);
};

/// @brief Holds the audio event listeners and feeds their thread with events and other work, for
/// any host: what a listener is and how work reaches it come from @p Invoker (`JsInvoker` for JS).
/// It does not run the listeners' thread; the host does.
///
/// It is also the one route to the listeners' thread: a host sends its other work, such as
/// settling a promise, through dispatchWork(). Events and that work arrive in the order they were
/// sent, like the spec's single task source per context:
///
/// - dispatchEventFromAudioThread() — real-time audio thread (e.g. `processNode()`), which must
///   not call `Invoker::invokeAsync`:
///
///     dispatchQueue_  -->  workerThread_  -->  Invoker::invokeAsync  -->  listeners
///
///   Enqueues through the caller's own AudioEventProducer so try_enqueue() is wait-free and
///   never allocates. Drops the event if the queue is full.
///
/// - dispatchEvent() and dispatchWork() — any other (non-RT) thread (worker, platform/JNI
///   callbacks, recorder cleanup, AudioAPIModule, etc.). Calls `Invoker::invokeAsync` itself, after
///   sending what dispatchQueue_ holds, so nothing overtakes an earlier audio-thread event.
///
/// On the listeners' thread an event looks its listeners up and calls each through
/// `Invoker::call`.
///
/// Anything that dispatches events keeps the event loop alive, so it can outlive the listeners'
/// host (a JS reload, or a native owner such as a recording session).
template <EventLoopInvoker Invoker>
class EventLoop : public EventDispatcher, public std::enable_shared_from_this<EventLoop<Invoker>> {
 public:
  using Handler = Invoker::Handler;
  using Context = Invoker::Context;
  using Work = Invoker::Work;

  explicit EventLoop(std::unique_ptr<Invoker> invoker)
      : invoker_(std::move(invoker)), dispatchQueue_(kDispatchCapacity) {
    // Dispatch worker: wait for an item, then send whatever is queued to the listeners' thread.
    workerThread_ = std::thread([this] {
      while (true) {
        itemsAvailable_.wait();
        if (isExiting_.load(std::memory_order_acquire)) {
          break;
        }

        std::scoped_lock lock(sendMutex_);
        sendQueuedAudioEvents();
      }
    });
  }

  ~EventLoop() override {
    isExiting_.store(true, std::memory_order_release);
    itemsAvailable_.signal(); // wake the worker so it observes isExiting_
    if (workerThread_.joinable()) {
      workerThread_.join();
    }
    std::scoped_lock lock(listenersMutex_);
    listeners_.clear();
  }

  DELETE_COPY_AND_MOVE(EventLoop);

  /// @return The listener's id, for `removeListener` and `dispatchEvent`.
  uint64_t addListener(AudioEvent eventName, Handler handler) {
    auto listenerId = listenerIdCounter_.fetch_add(1, std::memory_order_relaxed);
    std::scoped_lock lock(listenersMutex_);
    listeners_[eventName].insert_or_assign(listenerId, std::move(handler));
    return listenerId;
  }

  void removeListener(AudioEvent eventName, uint64_t listenerId) override {
    if (listenerId == 0) {
      return;
    }
    std::scoped_lock lock(listenersMutex_);
    listeners_[eventName].erase(listenerId);
  }

  /// @brief Posts an event from a non-audio thread to the listeners' thread.
  bool dispatchEvent(
      AudioEvent eventName,
      uint64_t listenerId,
      AudioEventPayload &&payload) noexcept override {
    dispatchWork(toWork(
        DispatchEvent{
            .event = eventName, .listenerId = listenerId, .payload = std::move(payload)}));
    return true;
  }

  /// @brief Queues @p work for the listeners' thread (the JS thread, for JS) and returns at once.
  /// It runs in order with the events: after every one dispatched before it, unless audio threads
  /// flood the queue (see sendQueuedAudioEvents()).
  /// @note Not for the audio thread: may lock and allocate.
  /// @note Runs only while its `Context` is alive. Otherwise it is dropped, and destroyed on any
  /// thread, so for JS it must hold no JS value directly; keep them in `RuntimeBound`.
  void dispatchWork(Work &&work) noexcept {
    std::scoped_lock lock(sendMutex_);
    sendQueuedAudioEvents();
    invoker_->invokeAsync(std::move(work));
  }

  std::shared_ptr<AudioEventProducer> createAudioEventProducer() override {
    return std::make_shared<AudioEventProducer>(dispatchQueue_);
  }

  /// @brief Enqueue an event from the real-time audio thread.
  /// Wait-free and allocation-free on the calling thread; drops when the queue is full.
  bool dispatchEventFromAudioThread(
      AudioEventProducer &producer,
      AudioEvent eventName,
      uint64_t listenerId,
      AudioEventPayload &&payload) noexcept override {
    auto &token = producer.token();
    if (!token.has_value()) {
      return false;
    }
    if (!dispatchQueue_.try_enqueue(
            *token,
            DispatchEvent{
                .event = eventName, .listenerId = listenerId, .payload = std::move(payload)})) {
      return false;
    }
    itemsAvailable_.signal();
    return true;
  }

 private:
  // Every live context's audio-thread producer holds at least one block (32 events) until it
  // is released, and audio-thread enqueues can only take blocks preallocated here.
#ifdef RN_AUDIO_API_NODE
  // The WPT harness runs dozens of test files in one process and most never close their
  // contexts, so it keeps far more producers alive than an app does.
  static constexpr size_t kDispatchCapacity = 8192;
#else
  static constexpr size_t kDispatchCapacity = 256;
#endif

  struct DispatchEvent {
    AudioEvent event{};
    uint64_t listenerId{kBroadcastListenerId};
    AudioEventPayload payload{EmptyPayload{}};
  };

  const std::unique_ptr<Invoker> invoker_;

  std::atomic<uint64_t> listenerIdCounter_{1};
  // Guards listeners_. Listeners are added and looked up on their own thread (the JS
  // thread for JS), but EventCaller removes a node's listener from native code: when the
  // node gets a new callback, and from whichever thread destroys the node. The audio thread
  // never touches the map (it only enqueues into dispatchQueue_), so this mutex is never taken
  // on the RT path.
  std::mutex listenersMutex_;
  std::unordered_map<AudioEvent, std::unordered_map<uint64_t, Handler>> listeners_;

  // Audio threads only: each binds its own AudioEventProducer to it.
  moodycamel::ConcurrentQueue<DispatchEvent> dispatchQueue_;
  // Held from taking an event off dispatchQueue_ until invoker_ has it, so nothing sent later can
  // pass it. Never taken by the audio thread.
  std::mutex sendMutex_;
  // Signalled once per queued item; workerThread_ waits on it instead of busy-spinning. The item
  // may be gone by then, sent by dispatchWork().
  moodycamel::LightweightSemaphore itemsAvailable_;
  std::atomic<bool> isExiting_{false};
  // Drains dispatchQueue_ and posts each event through invoker_.
  std::thread workerThread_;

  /// @note Caller holds sendMutex_.
  /// Capped so audio threads refilling the queue as fast as it drains can't hold dispatchWork()
  /// back forever.
  void sendQueuedAudioEvents() noexcept {
    DispatchEvent item;
    for (size_t sent = 0; sent < kDispatchCapacity && dispatchQueue_.try_dequeue(item); ++sent) {
      invoker_->invokeAsync(toWork(std::move(item)));
    }
  }

  Work toWork(DispatchEvent &&item) noexcept {
    // Weak: the event loop may be gone by the time the listeners' thread runs this.
    return [weak = this->weak_from_this(), item = std::move(item)](Context &context) {
      if (auto self = weak.lock()) {
        for (const auto &handler : self->listenersFor(item.event, item.listenerId)) {
          Invoker::call(context, handler, item.payload);
        }
      }
    };
  }

  /// A copy, so the listeners are called with the lock released: a listener may
  /// add or remove one, which would deadlock under it.
  std::vector<Handler> listenersFor(AudioEvent eventName, uint64_t listenerId) {
    std::vector<Handler> listeners;
    std::scoped_lock lock(listenersMutex_);
    auto it = listeners_.find(eventName);
    if (it == listeners_.end()) {
      return listeners;
    }

    if (listenerId == kBroadcastListenerId) {
      listeners.reserve(it->second.size());
      for (const auto &pair : it->second) {
        listeners.push_back(pair.second);
      }
    } else if (auto handlerIt = it->second.find(listenerId); handlerIt != it->second.end()) {
      listeners.push_back(handlerIt->second);
    }
    return listeners;
  }
};

} // namespace audioapi
