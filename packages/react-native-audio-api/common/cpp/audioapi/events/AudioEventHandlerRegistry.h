#pragma once

#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/AudioEventDispatcher.h>
#include <audioapi/events/AudioEventPayload.h>
#include <audioapi/events/AudioEventProducer.h>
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
/// - `post(work)`: runs `work` on the listeners' thread; called on the registry's worker, so it
///   must not block;
/// - `call(context, handler, payload)`: calls one listener, on that thread.
template <typename Invoker>
concept AudioEventInvoker = requires(
    const Invoker &invoker,
    std::function<void(typename Invoker::Context &)> work,
    Invoker::Context &context,
    const Invoker::Handler &handler,
    const AudioEventPayload &payload) {
  invoker.post(std::move(work));
  Invoker::call(context, handler, payload);
};

/// @brief Registry for audio event listeners with a built-in dispatcher, for any host: what a
/// listener is and how an event reaches it come from @p Invoker (`JsEventInvoker` for JS).
///
/// Events flow from native code to the listeners through a single lock-free queue:
///
///   [producers]  -->  dispatchQueue_  -->  workerThread_  -->  Invoker::post  -->  listeners
///
/// Both entry points enqueue a DispatchEvent and signal itemsAvailable_:
///
/// - dispatchEventFromAudioThread() — real-time audio thread (e.g. `processNode()`).
///   Enqueues through the caller's own AudioEventProducer so try_enqueue() is wait-free and
///   never allocates. Drops the event if the queue is full.
///
/// - dispatchEvent() — any other (non-RT) thread (worker, platform/JNI callbacks, recorder
///   cleanup, AudioAPIModule, etc.). All of them share one locked producer, never moodycamel's
///   implicit per-thread ones: with thread-local support off (iOS, ARM) an exited thread's
///   implicit producer keeps its partly used block forever, starving the audio-thread lanes.
///
/// workerThread_ waits on itemsAvailable_, drains dispatchQueue_, and posts each event to the
/// listeners' thread, where it looks the listeners up and calls each through `Invoker::call`.
///
/// Anything that dispatches events keeps the registry alive, so it can outlive the listeners'
/// host (a JS reload, or a native owner such as a recording session).
template <AudioEventInvoker Invoker>
class AudioEventHandlerRegistry
    : public AudioEventDispatcher,
      public std::enable_shared_from_this<AudioEventHandlerRegistry<Invoker>> {
 public:
  using Handler = Invoker::Handler;
  using Context = Invoker::Context;

  /// @param invokerArgs Constructs the `Invoker`.
  template <typename... InvokerArgs>
  explicit AudioEventHandlerRegistry(InvokerArgs &&...invokerArgs)
      : invoker_(std::forward<InvokerArgs>(invokerArgs)...),
        dispatchQueue_(kDispatchCapacity),
        nonAudioProducer_(dispatchQueue_) {
    // Dispatch worker: wait for an item, dequeue it, then post it to the listeners' thread.
    workerThread_ = std::thread([this] {
      while (true) {
        itemsAvailable_.wait();
        if (isExiting_.load(std::memory_order_acquire)) {
          break;
        }

        DispatchEvent item;
        if (!dispatchQueue_.try_dequeue(item)) {
          continue;
        }

        // Weak: the registry may be gone by the time the listeners' thread runs this.
        invoker_.post([weak = this->weak_from_this(),
                       event = item.event,
                       listenerId = item.listenerId,
                       payload = std::move(item.payload)](Context &context) {
          if (auto self = weak.lock()) {
            for (const auto &handler : self->handlersFor(event, listenerId)) {
              Invoker::call(context, handler, payload);
            }
          }
        });
      }
    });
  }

  ~AudioEventHandlerRegistry() override {
    isExiting_.store(true, std::memory_order_release);
    itemsAvailable_.signal(); // wake the worker so it observes isExiting_
    if (workerThread_.joinable()) {
      workerThread_.join();
    }
    std::scoped_lock lock(eventHandlersMutex_);
    eventHandlers_.clear();
  }

  DELETE_COPY_AND_MOVE(AudioEventHandlerRegistry);

  /// @return The listener's id, for `unregisterHandler` and `dispatchEvent`.
  uint64_t registerHandler(AudioEvent eventName, Handler handler) {
    auto listenerId = listenerIdCounter_.fetch_add(1, std::memory_order_relaxed);
    std::scoped_lock lock(eventHandlersMutex_);
    eventHandlers_[eventName].insert_or_assign(listenerId, std::move(handler));
    return listenerId;
  }

  void unregisterHandler(AudioEvent eventName, uint64_t listenerId) override {
    if (listenerId == 0) {
      return;
    }
    std::scoped_lock lock(eventHandlersMutex_);
    eventHandlers_[eventName].erase(listenerId);
  }

  /// @brief Enqueue an event from a non-audio thread.
  bool dispatchEvent(
      AudioEvent eventName,
      uint64_t listenerId,
      AudioEventPayload &&payload) noexcept override {
    {
      std::scoped_lock lock(nonAudioProducerMutex_);
      if (!dispatchQueue_.enqueue(
              nonAudioProducer_,
              DispatchEvent{
                  .event = eventName, .listenerId = listenerId, .payload = std::move(payload)})) {
        return false;
      }
    }
    itemsAvailable_.signal();
    return true;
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

  const Invoker invoker_;

  std::atomic<uint64_t> listenerIdCounter_{1};
  // Guards eventHandlers_. Listeners register and are looked up on their own thread (the JS
  // thread for JS), but EventCaller unregisters a node's listener from native code: when the
  // node gets a new callback, and from whichever thread destroys the node. The audio thread
  // never touches the map (it only enqueues into dispatchQueue_), so this mutex is never taken
  // on the RT path.
  std::mutex eventHandlersMutex_;
  std::unordered_map<AudioEvent, std::unordered_map<uint64_t, Handler>> eventHandlers_;

  // Single producer-to-consumer channel for every thread. Audio threads bind their own
  // AudioEventProducer to it; every other thread goes through nonAudioProducer_.
  moodycamel::ConcurrentQueue<DispatchEvent> dispatchQueue_;
  // Declared after dispatchQueue_ so the token can bind to it during construction.
  std::mutex nonAudioProducerMutex_;
  moodycamel::ProducerToken nonAudioProducer_;
  // Counts queued items; workerThread_ waits on it instead of busy-spinning.
  moodycamel::LightweightSemaphore itemsAvailable_;
  std::atomic<bool> isExiting_{false};
  // Drains dispatchQueue_ and posts each event through invoker_.
  std::thread workerThread_;

  /// A copy, so the listeners are called with the lock released: a listener may
  /// register or unregister, which would deadlock under it.
  std::vector<Handler> handlersFor(AudioEvent eventName, uint64_t listenerId) {
    std::vector<Handler> handlers;
    std::scoped_lock lock(eventHandlersMutex_);
    auto it = eventHandlers_.find(eventName);
    if (it == eventHandlers_.end()) {
      return handlers;
    }

    if (listenerId == kBroadcastListenerId) {
      handlers.reserve(it->second.size());
      for (const auto &pair : it->second) {
        handlers.push_back(pair.second);
      }
    } else if (auto handlerIt = it->second.find(listenerId); handlerIt != it->second.end()) {
      handlers.push_back(handlerIt->second);
    }
    return handlers;
  }
};

} // namespace audioapi
