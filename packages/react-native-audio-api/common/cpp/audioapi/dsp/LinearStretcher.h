#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/utils/Constants.h>

#include <array>
#include <cstddef>

namespace audioapi::dsp {

/// @brief Changes the playback rate of audio that arrives in blocks, so the pitch follows the
/// speed. Interpolation and the fractional read position continue across blocks.
/// @note Does not allocate. Not thread safe.
class LinearStretcher {
 public:
  /// @brief New input frames the next process() call needs to fill @p outputFrames.
  [[nodiscard]] size_t getRequiredInputFrames(size_t outputFrames, float playbackRate) const;

  /// @brief Renders @p outputFrames from the frames kept from earlier blocks and the first
  /// @p inputFrames of @p input, and silences the rest of the output.
  /// With fewer frames than getRequiredInputFrames() it holds the last one; with none of the
  /// required frames it renders silence and keeps its position.
  void process(
      const DSPAudioBuffer &input,
      size_t inputFrames,
      DSPAudioBuffer &output,
      size_t outputFrames,
      float playbackRate);

  /// @brief Renders what is left of the last input frame, which process() keeps until it has the
  /// next one to interpolate towards.
  /// @return Number of frames written to @p output; zero once nothing is left.
  size_t drainOutput(DSPAudioBuffer &output, size_t outputFrames, float playbackRate);

  /// @brief Starts over at the first frame of the next input.
  void reset();

 private:
  static constexpr size_t HISTORY_FRAMES = 2;

  std::array<std::array<float, HISTORY_FRAMES>, MAX_CHANNEL_COUNT> history_{};
  /// @brief Position of the next output frame, counted from the first frame of @ref history_; new
  /// input follows at HISTORY_FRAMES.
  double position_ = HISTORY_FRAMES;
};

} // namespace audioapi::dsp
