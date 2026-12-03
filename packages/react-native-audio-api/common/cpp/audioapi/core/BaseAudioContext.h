#pragma once

#include <audioapi/core/types/ContextState.h>
#include <audioapi/core/types/OscillatorType.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/Disposer.hpp>
#include <audioapi/core/utils/graph/Graph.h>
#include <audioapi/events/AudioEvent.h>
#include <audioapi/events/DeferredEventQueue.hpp>
#include <audioapi/events/EventCaller.hpp>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/CrossThreadEventScheduler.hpp>
#include <audioapi/utils/ThreadPool.hpp>

#include <audioapi/utils/Macros.h>
#include <atomic>
#include <cassert>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace audioapi {

class IAudioEventHandlerRegistry;
class PeriodicWave;
class AudioDestinationNode;
class BaseAudioContext;

class ContextPromiseResolver;
class ContextStateResolver;
class ContextRenderResolver;

/// Settles a state-only lifecycle promise (resume / suspend / close).
using LifecycleResolver = std::unique_ptr<ContextStateResolver>;
/// Settles the offline `startRendering` promise with the rendered buffer.
using RenderResolver = std::unique_ptr<ContextRenderResolver>;

/// A `unique_ptr` to one of the `ContextPromiseResolver` subclasses.
template <typename T>
concept ContextPromiseResolverPtr = std::same_as<T, std::unique_ptr<typename T::element_type>> &&
    std::derived_from<typename T::element_type, ContextPromiseResolver>;

/// A lifecycle body: receives the context and takes over the resolver the core method settles
/// or keeps for later. The resolver type says what the promise resolves with, so a body cannot
/// be handed the wrong one.
template <typename F, typename Resolver = LifecycleResolver>
concept LifecycleOperation = std::invocable<F, BaseAudioContext &, Resolver>;

class BaseAudioContext : public std::enable_shared_from_this<BaseAudioContext> {
 public:
  explicit BaseAudioContext(
      float sampleRate,
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry);
  virtual ~BaseAudioContext();
  DELETE_COPY_AND_MOVE(BaseAudioContext);

  ContextState getState() const;
  [[nodiscard]] bool isClosed() const {
    return state_.load(std::memory_order_acquire) == ContextState::CLOSED;
  }
  [[nodiscard]] float getSampleRate() const {
    return sampleRate_;
  }
  [[nodiscard]] double getCurrentTime() const;
  [[nodiscard]] std::size_t getCurrentSampleFrame() const;

  void setState(ContextState state);

  /// The value behind the JS `state` attribute. Read from the JSI getter on
  /// the JS thread.
  [[nodiscard]] ContextState getPublishedState() const {
    return publishedState_.load(std::memory_order_acquire);
  }

  /// Publishes an acknowledged transition to the JS-visible state.
  void setPublishedState(ContextState state) {
    publishedState_.store(state, std::memory_order_release);
  }

  /// JS thread. Wires the `statechange` listener registered by the TS context.
  void assignOnStateChangeCallbackId(uint64_t callbackId);

  /// Fires `statechange` for an acknowledged transition to @p state.
  void dispatchStateChange(ContextState state);

  [[nodiscard]] std::shared_ptr<PeriodicWave> createPeriodicWave(
      const std::vector<std::complex<float>> &complexData,
      bool disableNormalization,
      int length) const;

  /// @brief The shared wave of a basic oscillator type, built the first time it is asked for.
  /// @note JS thread only: building a wave allocates its tables, and the cache is unsynchronized.
  /// An audio-thread change of type gets the wave fetched here, on the JS thread.
  std::shared_ptr<PeriodicWave> getBasicWaveForm(OscillatorType type);

  /// @brief The graph, sharing ownership of this context: whoever holds the returned pointer keeps
  /// the context alive. Node and param HostObjects hold it, so a context is destroyed only after
  /// the last HostObject that can reach one of its nodes.
  /// @note Not callable while the context is being constructed or destroyed; the context itself
  /// uses `ownGraph()`.
  std::shared_ptr<utils::graph::Graph> getGraph() const;
  std::shared_ptr<IAudioEventHandlerRegistry> getAudioEventHandlerRegistry() const;
  utils::DisposerImpl<DISPOSER_PAYLOAD_SIZE> *getDisposer() const;

  /// @brief Lazily created pool shared by every ConvolverNode of this context. Nodes render
  /// sequentially on the one render thread, so sharing keeps the pool single-producer.
  /// @return The pool, or null when the context wants convolver tails computed inline.
  /// @note JS thread only.
  virtual std::shared_ptr<ConvolverThreadPool> getConvolverThreadPool();

  void processAudioEvents() {
    // Drain JS-thread scheduler first, then the GC-thread scheduler.
    // This preserves causality for the common case where a JS-thread
    // produced event logically happens-before a GC-thread cleanup event
    // on the same node (e.g. `onEnded = id` followed by HostObject
    // finalization that clears the callback id).
    audioEventScheduler_.processAllEvents(*this);
    gcAudioEventScheduler_.processAllEvents(*this);
    deferredEvents_.dispatchDue(getCurrentTime());
  }

  /// @brief Queue for events whose emitter cannot fire them itself, dispatched
  /// as `currentTime` reaches their due time. Owned here because the render
  /// loop is the only thing that advances the clock.
  /// @note Render-serialized only, like the queue itself.
  [[nodiscard]] DeferredEventQueue &getDeferredEvents() {
    return deferredEvents_;
  }

  /// @brief This context's dispatch lane, for nodes that emit events from the render thread.
  /// Every node of a context shares it because they all render on that one thread; a node of
  /// another context must never use it.
  [[nodiscard]] std::shared_ptr<AudioEventProducer> getAudioEventProducer() const {
    return audioEventProducer_;
  }

  template <typename F>
  bool scheduleAudioEvent(F &&event) noexcept { // NOLINT(cppcoreguidelines-missing-std-forward)
    std::scoped_lock lock(driverMutex_);
    if (isDriverRunning()) {
      return audioEventScheduler_.scheduleEvent(std::forward<F>(event));
    }

    // Sole consumer while the driver is stopped: drain any control messages that
    // were queued before the driver stopped (or before this sync call), then
    // run the new event. Keeps FIFO with the SPSC even on the sync path.
    audioEventScheduler_.processAllEvents(*this);
    event(*this);
    return true;
  }

  /// @brief Schedule an audio event produced on the JS runtime's finalizer
  /// (GC) thread. Uses a dedicated SPSC channel so the main
  /// `audioEventScheduler_` stays single-producer (JS thread).
  ///
  /// Call this from JSI HostObject destructors (which on Hermes fire on the
  /// concurrent GC thread) instead of `scheduleAudioEvent`, otherwise the
  /// GC thread and the JS thread will race on the same SPSC channel.
  ///
  /// @note Unlike `scheduleAudioEvent`, this does NOT fall through to a
  /// synchronous `event(*this)` when the context is not RUNNING. The
  /// finalizer thread must never touch context state directly, and the
  /// event handler itself must be safe to skip if the audio thread never
  /// drains it (e.g. context already closed).
  template <typename F>
  bool scheduleGCEvent(F &&event) noexcept {
    return gcAudioEventScheduler_.scheduleEvent(std::forward<F>(event));
  }

  /// @brief Runs a lifecycle control operation (resume / suspend / close / offline start)
  /// under `driverMutex_`, handing it this context and @p resolver. The context HostObject
  /// queues these on its serial promise lane, so operations on one context run FIFO and never
  /// on the JS thread.
  template <ContextPromiseResolverPtr Resolver, LifecycleOperation<Resolver> F>
  void runLifecycleOperation(F &&operation, Resolver resolver) {
    std::scoped_lock lock(driverMutex_);
    std::forward<F>(operation)(*this, std::move(resolver));
  }

  void processGraph(DSPAudioBuffer *buffer, int numFrames);

 protected:
  std::atomic<std::size_t> currentSampleFrame_{0};

  /// Serializes context lifecycle and driver control across the JS thread,
  /// the HostObject's promise lane, and the offline render thread.
  mutable std::mutex driverMutex_;
  std::atomic<ContextState> state_;

  /// @brief The graph for the context's own use, which must not extend its own lifetime.
  [[nodiscard]] utils::graph::Graph &ownGraph() const {
    return *graph_;
  }

  /// Debug-only: `driverMutex_` must already be held by the calling thread.
  void assertDriverMutexHeld() const {
#ifndef NDEBUG
    if (driverMutex_.try_lock()) {
      driverMutex_.unlock();
      assert(false && "driverMutex_ must be held by the current thread");
    }
#endif
  }

 private:
  const float sampleRate_;
  std::shared_ptr<IAudioEventHandlerRegistry> audioEventHandlerRegistry_;
  /// context's own lane into the registry's dispatch queue, shared with every node it owns.
  std::shared_ptr<AudioEventProducer> audioEventProducer_;

  EventCaller<AudioEvent::STATE_CHANGE> stateChangeEvent_;
  /// Ledger backing dispatchStateChange()'s dedupe; contexts start suspended.
  std::atomic<ContextState> lastDispatchedState_{ContextState::SUSPENDED};
  /// Backs the JS `state` attribute; written only via setPublishedState().
  std::atomic<ContextState> publishedState_{ContextState::SUSPENDED};

  std::shared_ptr<PeriodicWave> cachedSineWave_ = nullptr;
  std::shared_ptr<PeriodicWave> cachedSquareWave_ = nullptr;
  std::shared_ptr<PeriodicWave> cachedSawtoothWave_ = nullptr;
  std::shared_ptr<PeriodicWave> cachedTriangleWave_ = nullptr;
  static constexpr size_t AUDIO_SCHEDULER_CAPACITY = 1024;
  static constexpr size_t GC_AUDIO_SCHEDULER_CAPACITY = 256;
  CrossThreadEventScheduler<BaseAudioContext> audioEventScheduler_;
  /// Dedicated single-producer SPSC scheduler for events produced on the
  /// JS runtime's finalizer (GC) thread. Keeps `audioEventScheduler_`
  /// single-producer (JS thread) and avoids the MPSC-on-SPSC data race.
  CrossThreadEventScheduler<BaseAudioContext> gcAudioEventScheduler_;

  std::shared_ptr<ConvolverThreadPool> convolverThreadPool_;
  /// Solely owned: `getGraph()` hands out pointers that own the whole context instead, so the
  /// graph and its nodes cannot outlive it.
  std::unique_ptr<utils::graph::Graph> graph_;

  DeferredEventQueue deferredEvents_;

  [[nodiscard]] virtual bool isDriverRunning() const = 0;
};

} // namespace audioapi
