#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/utils/Constants.h>

#include <array>
#include <cstddef>

namespace audioapi::dsp {

/// @brief Hides jumps between consecutive blocks of a signal, which are heard as clicks, by ramping
/// from the last sample played over RAMP_FRAMES, or the whole block if it is shorter.
/// @note Every block played must go through process() or fadeOut(). Does not allocate. Not thread
/// safe.
class Declicker {
 public:
  /// About 3 ms: long enough not to click, short enough not to be heard as a fade.
  static constexpr size_t RAMP_FRAMES = 128;

  /// @brief Makes the next process() ramp in. Call when the signal is about to jump.
  void requestRamp() {
    rampRequested_ = true;
  }

  void process(DSPAudioBuffer &block);

  /// @brief Replaces @p block with a fade from the last sample played to silence. A requested ramp
  /// stays requested.
  void fadeOut(DSPAudioBuffer &block);

 private:
  void rampFromLastFrame(DSPAudioBuffer &block) const;
  void captureLastFrame(const DSPAudioBuffer &block);

  std::array<float, MAX_CHANNEL_COUNT> lastFrame_{};
  bool rampRequested_{false};
};

} // namespace audioapi::dsp
