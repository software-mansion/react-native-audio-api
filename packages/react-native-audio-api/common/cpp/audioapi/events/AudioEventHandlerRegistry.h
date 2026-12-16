#pragma once

#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/AudioEventPayload.h>
#include <audioapi/events/AudioEventProducer.h>
#include <audioapi/events/IAudioEventHandlerRegistry.h>
#include <audioapi/jsi/JsCallInvoker.h>
#include <audioapi/libs/concurrentqueue/concurrentqueue.h>
#include <audioapi/libs/concurrentqueue/lightweightsemaphore.h>
#include <audioapi/utils/Macros.h>
#include <jsi/jsi.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace audioapi {
using namespace facebook;

/// @brief Registry for audio event handlers with built-in dispatcher.
///
/// It is also the one route to JS: host objects settle their promises through it, as a
/// `JsCallInvoker`. JS gets a context's events and promises in the order they were sent, like the
/// spec's single task source per context:
///
/// - dispatchEventFromAudioThread() — real-time audio thread (e.g. `processNode()`), which must
///   not call jsInvoker_:
///
///     dispatchQueue_  -->  workerThread_  -->  jsInvoker_  -->  JS handlers
///
///   Enqueues through the caller's own AudioEventProducer so try_enqueue() is wait-free and
///   never allocates. Drops the event if the queue is full.
///
/// - dispatchEvent() and invokeAsync() — any other (non-RT) thread (worker, platform/JNI
///   callbacks, recorder cleanup, AudioAPIModule, etc.). Calls jsInvoker_ itself, after sending
///   what dispatchQueue_ holds, so nothing overtakes an earlier audio-thread event.
///
/// Handlers are registered/unregistered on the JS thread, and
/// handleEventOnJSThread() looks up and invokes the matching jsi::Function.
///
/// Anything that dispatches events keeps the registry alive, so it can outlive its runtime
/// (a JS reload, or a native owner such as a recording session). It therefore holds no runtime,
/// and its handlers are `RuntimeBound`: once their runtime is gone they are empty, and an event
/// still in flight reaches nothing.
class AudioEventHandlerRegistry : public IAudioEventHandlerRegistry,
                                  public std::enable_shared_from_this<AudioEventHandlerRegistry> {
 public:
  explicit AudioEventHandlerRegistry(const std::shared_ptr<JsCallInvoker> &jsInvoker);
  ~AudioEventHandlerRegistry() override;

  DELETE_COPY_AND_MOVE(AudioEventHandlerRegistry);

  uint64_t registerHandler(AudioEvent eventName, RuntimeBound<jsi::Function> handler) override;

  void unregisterHandler(AudioEvent eventName, uint64_t listenerId) override;

  /// @brief Posts an event from a non-audio thread to the JS thread.
  bool dispatchEvent(
      AudioEvent eventName,
      uint64_t listenerId,
      AudioEventPayload &&payload) noexcept override;

  /// @brief Queues @p call for the JS thread, after every event the audio threads have queued.
  /// @note Not for the audio thread: may lock and allocate.
  void invokeAsync(JsCall &&call) noexcept override;

  std::shared_ptr<AudioEventProducer> createAudioEventProducer() override;

  /// @brief Enqueue an event from the real-time audio thread.
  /// Wait-free and allocation-free on the calling thread; drops when the queue is full.
  bool dispatchEventFromAudioThread(
      AudioEventProducer &producer,
      AudioEvent eventName,
      uint64_t listenerId,
      AudioEventPayload &&payload) noexcept override;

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

  std::atomic<uint64_t> listenerIdCounter_{1};
  const std::shared_ptr<JsCallInvoker> jsInvoker_;
  // Guards eventHandlers_. register/unregister run on the JS thread (and node
  // destruction may run on the AudioDestructor worker), while handleEventOnJSThread
  // reads it on the JS thread. The audio thread never touches the map (it only
  // enqueues into dispatchQueue_), so this mutex is never taken on the RT path.
  std::mutex eventHandlersMutex_;
  std::unordered_map<AudioEvent, std::unordered_map<uint64_t, RuntimeBound<jsi::Function>>>
      eventHandlers_;

  // Audio threads only: each binds its own AudioEventProducer to it.
  moodycamel::ConcurrentQueue<DispatchEvent> dispatchQueue_;
  // Held from taking an event off dispatchQueue_ until jsInvoker_ has it, so nothing sent later
  // can pass it. Never taken by the audio thread.
  std::mutex sendMutex_;
  // Signalled once per queued item; workerThread_ waits on it instead of busy-spinning. The item
  // may be gone by then, sent by invokeAsync().
  moodycamel::LightweightSemaphore itemsAvailable_;
  std::atomic<bool> isExiting_{false};
  // Drains dispatchQueue_ and posts each event to the JS thread via jsInvoker_.
  std::thread workerThread_;

  /// @note Caller holds sendMutex_.
  void sendQueuedAudioEvents() noexcept;
  JsCall toJsCall(DispatchEvent &&item) noexcept;
  void handleEventOnJSThread(
      jsi::Runtime &runtime,
      AudioEvent eventName,
      uint64_t listenerId,
      const AudioEventPayload &payload);
  static void invokeHandler(
      jsi::Runtime &runtime,
      const RuntimeBound<jsi::Function> &handler,
      const AudioEventPayload &payload);
};

} // namespace audioapi
