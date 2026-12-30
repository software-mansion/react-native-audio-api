#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/dsp/FrameReader.h>
#include <audioapi/dsp/Wsola.h>

#include <cstddef>

namespace audioapi::dsp {

/// @brief Plays the frames of a FrameReader at any speed and pitch, without latency: it reads them
/// ahead of time, so the reader is further than what is heard. The output ends on the last frame.
/// @note Only configure() allocates. Not thread safe.
class TimeStretcher {
 public:
  void configure(size_t channels, float sampleRate);

  [[nodiscard]] bool isConfigured() const {
    return readBlock_.getSize() > 0;
  }

  /// @brief Renders @p frames to @p startOffset in @p output, and silence around them.
  /// @param rate In (0, Wsola::MAX_PLAYBACK_RATE].
  /// @return Whether the last frame of the source is among them.
  bool render(
      FrameReader &reader,
      DSPAudioBuffer &output,
      size_t startOffset,
      size_t frames,
      float rate,
      float pitchFactor);

  /// @brief Frames that were read but not heard yet.
  [[nodiscard]] double heldFrames() const {
    return heldFrames_;
  }

  /// @brief Forgets the last frames that were read and not used, for the caller to move the reader
  /// back by as many.
  /// @return How many that is.
  size_t giveBack();

 private:
  Wsola wsola_;
  DSPAudioBuffer readBlock_;
  double heldFrames_{0.0};

  /// @brief Reads until `frames` are held and `outputFrames` can be rendered.
  /// @return Whether the source has ended, so what is held is all that is left of it.
  bool readAhead(FrameReader &reader, double frames, size_t outputFrames, float pitchFactor);
};

} // namespace audioapi::dsp
