#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/dsp/FrameReader.h>
#include <audioapi/dsp/Wsola.h>

#include <cstddef>

namespace audioapi::dsp {

/// @brief Plays the frames of a FrameReader at any speed and pitch, without latency: it reads them
/// ahead of time, so the reader is further than what is heard. The output ends on the last frame.
/// When the reader has nothing for now, it plays what it holds and later goes on from there.
/// @note Only configure() allocates. Not thread safe.
class TimeStretcher {
 public:
  void configure(size_t channels, float sampleRate);

  [[nodiscard]] bool isConfigured() const {
    return readBlock_.getSize() > 0;
  }

  /// @brief Renders @p frames to @p startOffset in @p output, and silence around them.
  /// @param rate In (0, Wsola::MAX_PLAYBACK_RATE].
  /// @param pitchFactor The same as @p rate lets the pitch follow the speed.
  /// @return How many it rendered: fewer at the end, and when the reader has nothing for now. It was
  /// the end when the reader has ended and heldFrames() is 0.
  size_t render(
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

  /// @brief Forgets everything, for the reader to go on from somewhere else.
  void reset();

 private:
  Wsola wsola_;
  DSPAudioBuffer readBlock_;
  double heldFrames_{0.0};
  /// Whether to go on with less input than usual. Starting with that little would run dry right away.
  bool isPlaying_{false};

  /// @brief Reads until `frames` are held and `outputFrames` can be rendered.
  /// @return false when the reader had fewer.
  bool readAhead(FrameReader &reader, double frames, size_t outputFrames, float pitchFactor);
};

} // namespace audioapi::dsp
