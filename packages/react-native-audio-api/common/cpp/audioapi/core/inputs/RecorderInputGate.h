#pragma once

#include <audioapi/core/utils/AudioThreadGate.h>
#include <audioapi/utils/FatFunction.hpp>
#include <audioapi/utils/Macros.h>

#include <utility>

namespace audioapi {

/// @brief Lets the audio thread reach the recorder only while armed, without taking a lock.
class RecorderInputGate {
 public:
  /// @p channels holds @p channelCount pointers to @p numFrames float32 samples each.
  using Sink = FatFunction<
      sizeof(void *),
      void(const float *const *channels, int channelCount, int numFrames)>;

  explicit RecorderInputGate(Sink sink) : sink_(std::move(sink)) {}
  DELETE_COPY_AND_MOVE(RecorderInputGate);
  ~RecorderInputGate() = default;

  /// @brief Taken first in a platform callback: disarmAndWait() waits for its whole body. Empty
  /// when disarmed at entry; the callback then returns without touching anything.
  struct Pass {
    /// @note Audio callback thread only.
    explicit Pass(RecorderInputGate &gate) : gate(gate), threadPass(gate.threadGate_.enter()) {}
    DELETE_COPY_AND_MOVE(Pass);
    /// @note Audio callback thread only.
    ~Pass() = default;

    explicit operator bool() const {
      return static_cast<bool>(threadPass);
    }

    /// Passes @p frames on to the Sink when admitted.
    template <typename... Frames>
    void deliver(Frames &&...frames) const {
      if (threadPass) {
        gate.sink_(std::forward<Frames>(frames)...);
      }
    }

    RecorderInputGate &gate;
    const AudioThreadGate::Pass threadPass;
  };

  /// @note Audio callback thread only.
  [[nodiscard]] Pass enter() {
    return Pass(*this);
  }

  /// @note Recorder control thread only.
  void arm() {
    threadGate_.arm();
  }

  /// @brief Stops delivery and blocks until in-flight callbacks leave the gate.
  /// @note Recorder control thread only. Never call from an input callback.
  void disarmAndWait() {
    threadGate_.disarmAndWait();
  }

 private:
  const Sink sink_;
  AudioThreadGate threadGate_;
};

} // namespace audioapi
