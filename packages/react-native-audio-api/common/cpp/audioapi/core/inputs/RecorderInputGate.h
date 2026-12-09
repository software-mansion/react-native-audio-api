#pragma once

#include <audioapi/core/utils/AudioThreadGate.h>
#include <audioapi/utils/FatFunction.hpp>

#include <utility>

namespace audioapi {

/// @brief An `AudioThreadGate` that hands input frames to the recorder's Sink, only to a callback
/// holding an admitted pass. A platform callback takes `enter()` as its first statement, so
/// disarmAndWait() waits for its whole body.
class RecorderInputGate : public AudioThreadGate {
 public:
  /// @p channels holds @p channelCount pointers to @p numFrames float32 samples each.
  using Sink = FatFunction<
      sizeof(void *),
      void(const float *const *channels, int channelCount, int numFrames)>;

  explicit RecorderInputGate(Sink sink) : sink_(std::move(sink)) {}

  /// Passes @p frames on to the Sink when @p pass, taken from this gate, is admitted.
  /// @note Audio callback thread only.
  template <typename... Frames>
  void deliver(const AudioThreadPass &pass, Frames &&...frames) const {
    if (pass.isAdmitted()) {
      sink_(std::forward<Frames>(frames)...);
    }
  }

 private:
  const Sink sink_;
};

} // namespace audioapi
