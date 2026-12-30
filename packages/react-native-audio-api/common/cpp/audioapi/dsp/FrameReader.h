#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/utils/Macros.h>

#include <cstddef>

namespace audioapi::dsp {

/// @brief Hands out the frames of a source in the order they are played, at their natural speed.
/// @note Audio Thread only
class FrameReader {
 public:
  FrameReader() = default;
  virtual ~FrameReader() = default;
  DELETE_COPY_AND_MOVE(FrameReader);

  /// @brief Writes the next frames to the beginning of @p output.
  /// @return How many; fewer than @p frames only when the source has ended.
  virtual size_t read(DSPAudioBuffer &output, size_t frames) = 0;
};

} // namespace audioapi::dsp
