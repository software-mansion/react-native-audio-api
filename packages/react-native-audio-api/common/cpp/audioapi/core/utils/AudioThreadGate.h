#pragma once

#include <audioapi/utils/Macros.h>

#include <atomic>
#include <cstdint>

namespace audioapi {

/// @brief Admits audio-thread callbacks only while armed; disarmAndWait() returns once none is
/// inside. Lock-free. Known elsewhere as rundown protection (the Windows kernel's name).
///
/// Each side stores one atomic and loads the other, so all four operations are seq_cst: with
/// acquire/release both loads can miss the other's store (store-buffering).
class AudioThreadGate {
 public:
  /// @note Any thread, before sharing the gate with callbacks.
  AudioThreadGate() = default;
  DELETE_COPY_AND_MOVE(AudioThreadGate);
  /// @note Any thread, once all passes are gone and no further access is possible.
  ~AudioThreadGate() = default;

  /// @brief Taken first in a callback: waitForQuiescence() waits for its whole scope. Empty when
  /// disarmed at entry.
  class Pass {
   public:
    /// @note Audio callback thread only.
    explicit Pass(AudioThreadGate &gate);
    DELETE_COPY_AND_MOVE(Pass);
    /// @note Audio callback thread only.
    ~Pass();

    /// @note Audio callback thread only, within the pass's scope.
    explicit operator bool() const {
      return isAdmitted_;
    }

   private:
    AudioThreadGate &gate_;
    bool isAdmitted_;
  };

  /// @note Audio callback thread only.
  [[nodiscard]] Pass enter() {
    return Pass(*this);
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
  std::atomic<bool> armed_{false};
  std::atomic<uint32_t> callbacksInFlight_{0};
};

} // namespace audioapi
