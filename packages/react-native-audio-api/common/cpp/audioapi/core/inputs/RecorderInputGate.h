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
    explicit Pass(RecorderInputGate &gate) : gate(gate), threadPass(gate.threadGate_.enter()) {}
    DELETE_COPY_AND_MOVE(Pass);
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

  [[nodiscard]] Pass enter() {
    return Pass(*this);
  }

  void arm() {
    threadGate_.arm();
  }

  void disarmAndWait() {
    threadGate_.disarmAndWait();
  }

 private:
  const Sink sink_;
  AudioThreadGate threadGate_;
};

} // namespace audioapi
