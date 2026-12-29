#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/buffer/BufferReader.h>
#include <audioapi/dsp/TimeStretcher.h>

#include <cstddef>
#include <memory>

namespace audioapi {

/// @brief Plays an AudioBuffer: from where, how fast, at which pitch and in which loop.
/// With pitch correction it reads the buffer ahead of what is heard. That stays in here: positions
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

  /// @return The buffer it had before, which must not be freed on the audio thread.
  [[nodiscard]] std::shared_ptr<AudioBuffer> exchangeBuffer(std::shared_ptr<AudioBuffer> buffer);
  [[nodiscard]] bool hasBuffer() const {
    return reader_.hasBuffer();
  }

  void setLoop(bool loop);
  /// @brief In seconds. The whole buffer loops while the loop points are not a valid range.
  void setLoopStart(double loopStart);
  void setLoopEnd(double loopEnd);

  /// @brief Goes to @p time, in seconds, or to the end of the played range if that comes first.
  /// @note Needs a buffer, and to come before the first process().
  void seek(double time) {
    reader_.seek(time);
  }

  /// @brief Limits playback to this many seconds of the buffer, counted across loops.
  /// @note Needs a buffer.
  void setDuration(double duration) {
    reader_.setDuration(duration);
  }

  /// @param speed Not zero. Negative plays backwards, which pitch correction does not support.
  /// @param pitchFactor Used with pitch correction only; without it the pitch follows the speed.
  /// @return Whether playback has ended.
  bool process(
      DSPAudioBuffer &output,
      size_t startOffset,
      size_t frames,
      float speed,
      float pitchFactor);

  /// @brief The time in the buffer, in seconds.
  /// @note Needs a buffer.
  [[nodiscard]] double getTime() const {
    return reader_.getHeardTime(stretcher_.heldFrames());
  }

  /// @brief How many times playback has looped since the last call.
  /// @note Needs a buffer.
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
