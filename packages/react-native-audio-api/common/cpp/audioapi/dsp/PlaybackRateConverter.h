#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/dsp/LinearStretcher.h>
#include <audioapi/dsp/WsolaStretcher.h>

#include <cstddef>
#include <cstdint>

namespace audioapi::dsp {

/// @brief Plays audio that arrives in blocks at a changing playback rate, with or without
/// preserving its pitch. Per block: updateMode(), put getRequiredInputFrames() frames into
/// getInputBuffer(), then process().
/// @note Only configure() allocates. Not thread safe.
class PlaybackRateConverter {
 public:
  static constexpr float MAX_PLAYBACK_RATE = WsolaStretcher::MAX_PLAYBACK_RATE;

  void configure(size_t channels, float sampleRate);

  /// @brief Picks how the next blocks are converted. A change drops the audio still held.
  /// @return Whether it changed, so the output may jump.
  bool updateMode(float playbackRate, bool preservesPitch);

  /// @brief Never more than getInputBuffer() holds, for a block of up to RENDER_QUANTUM_SIZE
  /// frames at a rate in (0, MAX_PLAYBACK_RATE].
  [[nodiscard]] size_t getRequiredInputFrames(size_t outputFrames, float playbackRate) const;

  [[nodiscard]] DSPAudioBuffer &getInputBuffer() {
    return inputBuffer_;
  }

  /// @brief Renders @p outputFrames from the first @p inputFrames of the input buffer, which may be
  /// fewer than required.
  /// @return Input frames played; the rest of @p inputFrames was only read ahead.
  size_t
  process(size_t inputFrames, DSPAudioBuffer &output, size_t outputFrames, float playbackRate);

  /// @brief Renders audio still held, once there is no more input.
  /// @return Number of frames written to @p output; zero once nothing is left.
  size_t drainOutput(DSPAudioBuffer &output, size_t outputFrames, float playbackRate);

  /// @brief Drops the audio still held.
  void reset();

 private:
  enum class Mode : std::uint8_t { Passthrough, Linear, Wsola };

  /// @brief Input frames the next block plays, before rounding up to whole frames.
  [[nodiscard]] double wsolaFramesDue(size_t outputFrames, float playbackRate) const;

  Mode mode_{Mode::Passthrough};
  LinearStretcher linearStretcher_;
  WsolaStretcher wsolaStretcher_;
  /// Part of a frame, in [0, 1), that rounding up has counted as played too early. Carried to the
  /// next block; otherwise the position and the WSOLA input would run ahead of the rate.
  double wsolaFramesAhead_{0.0};
  DSPAudioBuffer inputBuffer_;
};

} // namespace audioapi::dsp
