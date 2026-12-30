#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/audiodata/AudioContent.h>
#include <audioapi/core/sources/buffer/BufferReader.h>
#include <audioapi/dsp/TimeStretcher.h>

#include <cstddef>
#include <memory>

namespace audioapi {

/// @brief Plays audio content: from where, how fast, at which pitch and in which loop.
/// With pitch correction it reads ahead of what is heard. That stays in here: positions
/// and loops are the ones that are heard, and every change is heard at once.
/// @note Audio Thread only, except for the constructor and enablePitchCorrection().
class BufferProcessor {
 public:
  explicit BufferProcessor(float outputSampleRate)
      : outputSampleRate_(outputSampleRate), reader_(outputSampleRate) {}

  /// @brief From now on, the speed does not change the pitch.
  /// @note Allocates, so call it before the audio thread has a buffer to play.
  void enablePitchCorrection(size_t channels) {
    stretcher_.configure(channels, outputSampleRate_);
  }

  /// @return The content it had before, which must not be freed on the audio thread.
  [[nodiscard]] std::shared_ptr<AudioContent> exchangeContent(
      std::shared_ptr<AudioContent> content);
  [[nodiscard]] bool hasContent() const {
    return reader_.hasContent();
  }

  void setLoop(bool loop);
  /// @brief In seconds. All of it loops while the loop points are not a valid range.
  void setLoopStart(double loopStart);
  void setLoopEnd(double loopEnd);

  /// @brief Goes to @p time, in seconds, or to the end of the content if that comes first.
  /// @note Needs content, and to come before the first process().
  void seek(double time) {
    reader_.seek(time);
  }

  /// @brief Limits playback to this many seconds of the content, counted across loops.
  /// @note Needs content.
  void setDuration(double duration) {
    reader_.setDuration(duration);
  }

  /// @param speed 0 holds the current sample, or is silent with pitch correction. Negative plays
  /// backwards, which pitch correction does not support.
  /// @param pitchFactor Used with pitch correction only; without it the pitch follows the speed.
  /// @return Whether playback has ended.
  bool process(
      DSPAudioBuffer &output,
      size_t startOffset,
      size_t frames,
      float speed,
      float pitchFactor);

  /// @brief The time in the content, in seconds.
  /// @note Needs content.
  [[nodiscard]] double getTime() const {
    return reader_.getHeardTime(stretcher_.heldFrames());
  }

  /// @brief How many times playback has looped since the last call.
  /// @note Needs content.
  int takeLoops() {
    return reader_.takeHeardLoops(stretcher_.heldFrames());
  }

 private:
  const float outputSampleRate_;
  BufferReader reader_;
  dsp::TimeStretcher stretcher_;

  /// @brief Has to come before every change of the loop: what was read ahead follows the old one.
  void rereadAhead();
};

} // namespace audioapi
