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
  AudioThreadGate() = default;
  DELETE_COPY_AND_MOVE(AudioThreadGate);
  ~AudioThreadGate() = default;

  /// @brief Taken first in a callback: waitForQuiescence() waits for its whole scope. Empty when
  /// disarmed at entry.
  class Pass {
   public:
    explicit Pass(AudioThreadGate &gate);
    DELETE_COPY_AND_MOVE(Pass);
    ~Pass();

    explicit operator bool() const {
      return isAdmitted_;
    }

   private:
    AudioThreadGate &gate_;
    bool isAdmitted_;
  };

  [[nodiscard]] Pass enter() {
    return Pass(*this);
  }

  void arm();
  void disarm();
  /// Returns once no Pass taken before the call is alive. Passes taken after a disarm() are empty.
  void waitForQuiescence() const;
  void disarmAndWait();

  [[nodiscard]] bool isArmed() const {
    return armed_.load(std::memory_order_acquire);
  }

 private:
  std::atomic<bool> armed_{false};
  std::atomic<uint32_t> callbacksInFlight_{0};
};

} // namespace audioapi
