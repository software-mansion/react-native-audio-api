#pragma once

#include <audioapi/utils/Macros.h>

#include <atomic>
#include <cstdint>

namespace audioapi {

class AudioThreadGate;

/// @brief Taken first in a callback: AudioThreadGate::waitForQuiescence() waits for its whole
/// scope. Not admitted when the gate was disarmed at entry.
class AudioThreadPass {
 public:
  /// @note Audio callback thread only.
  explicit AudioThreadPass(AudioThreadGate &gate);
  DELETE_COPY_AND_MOVE(AudioThreadPass);
  /// @note Audio callback thread only.
  ~AudioThreadPass();

  /// @note Audio callback thread only, within the pass's scope.
  [[nodiscard]] bool isAdmitted() const {
    return isAdmitted_;
  }

 private:
  AudioThreadGate &gate_;
  bool isAdmitted_;
};

/// @brief Admits audio-thread callbacks only while armed; disarmAndWait() returns once none is
/// inside. Lock-free. Known elsewhere as rundown protection (the Windows kernel's name).
///
/// Each side stores one atomic and then loads the other: a pass increments `callbacksInFlight_`
/// and loads `armed_`, a disarm stores `armed_` and the wait loads `callbacksInFlight_`. Those four
/// are seq_cst: with acquire/release both loads can miss the other's store (store-buffering). The
/// decrement when a pass ends is only a release: the wait's seq_cst load acquires it, so everything
/// the callback did happens-before whatever the waiter does once waitForQuiescence() returns.
class AudioThreadGate {
 public:
  /// @note Any thread, before sharing the gate with callbacks.
  AudioThreadGate() = default;
  DELETE_COPY_AND_MOVE(AudioThreadGate);
  /// @note Any thread, once all passes are gone and no further access is possible.
  ~AudioThreadGate() = default;

  /// @note Audio callback thread only.
  [[nodiscard]] AudioThreadPass enter() {
    return AudioThreadPass(*this);
  }

  /// @note Any thread. Serialize with other lifecycle operations.
  void arm();

  /// @note Any thread, including a callback stopping itself. Does not wait for passes.
  void disarm();

  /// @brief Blocks until no pass is alive. Disarm first to prevent new admissions.
  /// @note Control thread only. Never call while holding a pass.
  void waitForQuiescence() const;

  /// @brief Stops admitting callbacks and blocks until no pass is alive.
  /// @note Control thread only. Never call while holding a pass.
  void disarmAndWait();

  /// @note Any thread.
  [[nodiscard]] bool isArmed() const {
    return armed_.load(std::memory_order_acquire);
  }

 private:
  friend class AudioThreadPass;

  std::atomic<bool> armed_{false};
  std::atomic<uint32_t> callbacksInFlight_{0};
};

} // namespace audioapi
