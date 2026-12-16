#pragma once

#include <audioapi/core/types/ContextState.h>
#include <audioapi/core/types/OscillatorType.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/Disposer.hpp>
#include <audioapi/core/utils/graph/Graph.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/CrossThreadEventScheduler.hpp>
#include <audioapi/utils/ThreadPool.hpp>
#include <audioapi/utils/events/StateChangeDispatcher.h>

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

class BaseAudioContext : public std::enable_shared_from_this<BaseAudioContext> {
 public:
  explicit BaseAudioContext(
      float sampleRate,
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry);
  virtual ~BaseAudioContext();
  DELETE_COPY_AND_MOVE(BaseAudioContext);

  [[nodiscard]] bool isClosed() const {
    return state_.load(std::memory_order_acquire) == ContextState::CLOSED;
  }
  /// Whether the render thread owns the graph and the event queue. Stays true while the output
  /// stream is dead or interrupted: it can come back at any moment, on another thread.
  [[nodiscard]] bool isRendering() const {
    return state_.load(std::memory_order_acquire) == ContextState::RUNNING;
  }
  [[nodiscard]] float getSampleRate() const {
    return sampleRate_;
  }
  [[nodiscard]] double getCurrentTime() const;
  [[nodiscard]] std::size_t getCurrentSampleFrame() const;

  /// The engine's own state. JS may not have been told about it yet: the TS context keeps the value
  /// of the `state` attribute.
  [[nodiscard]] ContextState getState() const {
    return state_.load(std::memory_order_acquire);
  }

  /// JS thread. Wires the `statechange` listener registered by the TS context.
  void assignOnStateChangeCallbackId(uint64_t callbackId);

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
  /// uses `graph_`.
  std::shared_ptr<utils::graph::Graph> getGraph() const;
  std::shared_ptr<IAudioEventHandlerRegistry> getAudioEventHandlerRegistry() const;
  utils::DisposerImpl<DISPOSER_PAYLOAD_SIZE> *getDisposer() const;

  /// @brief Lazily created pool shared by every ConvolverNode of this context. Nodes render
  /// sequentially on the one render thread, so sharing keeps the pool single-producer.
  /// @return The pool, or null when the context wants convolver tails computed inline.
  /// @note JS thread only.
  virtual std::shared_ptr<ConvolverThreadPool> getConvolverThreadPool();

  void processAudioEvents() {
    audioEventScheduler_.processAllEvents(*this);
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
    if (isRendering()) {
      return audioEventScheduler_.scheduleEvent(std::forward<F>(event));
    }

    // Sole consumer while nothing renders: drain any control messages that
    // were queued before rendering stopped (or before this sync call), then
    // run the new event. Keeps FIFO with the SPSC even on the sync path.
    audioEventScheduler_.processAllEvents(*this);
    event(*this);
    return true;
  }

  /// @brief Runs a lifecycle control operation (resume / suspend / close / offline start)
  /// under `driverMutex_`, then fires `statechange` if it changed the state. The context HostObject
  /// queues these on its serial promise lane, so operations on one context run FIFO and never on
  /// the JS thread.
  /// @note @p operation settles the JS promise itself, so that JS learns the new state from the
  /// promise before the event.
  template <std::invocable F>
  void runLifecycleOperation(F &&operation) {
    std::scoped_lock lock(driverMutex_);
    std::forward<F>(operation)();
    dispatchStateChange(getState());
  }

  void processGraph(DSPAudioBuffer *buffer, int numFrames);

 protected:
  std::atomic<std::size_t> currentSampleFrame_{0};

  /// Serializes context lifecycle and driver control across the JS thread,
  /// the HostObject's promise lane, and the offline render thread.
  mutable std::mutex driverMutex_;
  std::atomic<ContextState> state_;

  void setState(ContextState state);

  /// Fires `statechange`, unless JS already knows @p state. Call it after settling the promise of
  /// the transition, if there is one: JS updates the `state` attribute on that.
  void dispatchStateChange(ContextState state);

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
  StateChangeDispatcher stateChange_;

  std::shared_ptr<PeriodicWave> cachedSineWave_ = nullptr;
  std::shared_ptr<PeriodicWave> cachedSquareWave_ = nullptr;
  std::shared_ptr<PeriodicWave> cachedSawtoothWave_ = nullptr;
  std::shared_ptr<PeriodicWave> cachedTriangleWave_ = nullptr;
  static constexpr size_t AUDIO_SCHEDULER_CAPACITY = 1024;
  CrossThreadEventScheduler<BaseAudioContext> audioEventScheduler_;

  std::shared_ptr<ConvolverThreadPool> convolverThreadPool_;

 protected:
  const std::unique_ptr<utils::graph::Graph> graph_;
};

} // namespace audioapi
