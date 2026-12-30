#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/dsp/FrameReader.h>

#include <cstddef>
#include <limits>
#include <memory>
#include <utility>

namespace audioapi {

/// @brief Reads an AudioBuffer from any position, at any speed and in both directions, in a loop or
/// not, and resamples it to the output rate.
/// Positions are frames of the buffer, and fractional: playback can be between two of them.
/// @note Audio Thread only, except for the constructor.
class BufferReader final : public dsp::FrameReader {
 public:
  explicit BufferReader(float outputSampleRate) : outputSampleRate_(outputSampleRate) {}

  /// @return The buffer it had before, which must not be freed on the audio thread.
  [[nodiscard]] std::shared_ptr<AudioBuffer> exchangeBuffer(std::shared_ptr<AudioBuffer> buffer);
  [[nodiscard]] bool hasBuffer() const {
    return buffer_ != nullptr;
  }

  void setLoop(bool loop) {
    settleUnheardLoops();
    loop_ = loop;
  }
  /// @brief In seconds. The whole buffer loops while the loop points are not a valid range.
  void setLoopStart(double loopStart) {
    settleUnheardLoops();
    loopStart_ = loopStart;
  }
  void setLoopEnd(double loopEnd) {
    settleUnheardLoops();
    loopEnd_ = loopEnd;
  }

  [[nodiscard]] double getPosition() const {
    return position_;
  }
  void setPosition(double position) {
    position_ = position;
  }
  /// @brief Goes to @p time, in seconds, or to the end of the played range if that comes first.
  /// @note Needs a buffer.
  void seek(double time);

  /// @brief Limits playback to this many buffer frames, counted across loops. It ends there even
  /// when looping.
  void setFrameBudget(double frames);
  /// @brief The same in seconds of the buffer.
  /// @note Needs a buffer.
  void setDuration(double duration);

  /// @brief Renders at @p rate, backwards when it is negative, and silence once playback has ended.
  /// @return Number of frames rendered before the end.
  size_t render(DSPAudioBuffer &output, size_t startOffset, size_t frames, double rate);

  /// @brief Renders at the natural speed.
  size_t read(DSPAudioBuffer &output, size_t frames) override {
    return render(output, 0, frames, 1.0);
  }

  /// @brief Whether the last render() got to the end.
  [[nodiscard]] bool hasEnded() const override {
    return isAtBoundary() && !continuesPastBoundary();
  }

  /// @name After reading ahead at the natural speed
  /// Take a number of output frames that were read, but not heard.
  /// @note Need a buffer.
  /// @{

  /// @brief Goes back to where reading was `outputFrames` ago, so that they can be read again.
  void rewind(double outputFrames);
  /// @brief The time in the buffer that is heard now, in seconds.
  [[nodiscard]] double getHeardTime(double unheardFrames) const;
  /// @brief How many times playback has looped since the last call, as far as it was heard.
  int takeHeardLoops(double unheardFrames);
  /// @}

 private:
  const float outputSampleRate_;
  std::shared_ptr<AudioBuffer> buffer_;

  bool loop_ = false;
  double loopStart_ = 0.0;
  double loopEnd_ = 0.0;

  double position_ = 0.0;
  /// Fractional, because interpolated playback spends `|rate|` buffer frames per output frame.
  double frameBudget_ = std::numeric_limits<double>::infinity();
  int unheardLoops_ = 0;
  int settledLoops_ = 0;

  /// The played range and the direction, fixed for one render().
  size_t startFrame_ = 0;
  size_t endFrame_ = 0;
  bool isReverse_ = false;

  struct PlaybackPoint {
    double position;
    /// How many times playback loops between here and `position_`.
    int loops;
  };
  [[nodiscard]] PlaybackPoint pointBefore(double outputFrames) const;

  /// @brief Counts loops as heard before the loop changes: the way back through them has the length
  /// of the old one. Only for what could not be rewound, so it is about 20 ms early at most.
  void settleUnheardLoops() {
    settledLoops_ += std::exchange(unheardLoops_, 0);
  }

  [[nodiscard]] double getRangeStart() const;
  [[nodiscard]] double getRangeEnd() const;

  [[nodiscard]] bool isAtBoundary() const;
  [[nodiscard]] bool continuesPastBoundary() const {
    return loop_ && frameBudget_ > 0.0;
  }
  /// @return false when playback ends here.
  bool crossBoundary();

  void renderBlock(DSPAudioBuffer &output, size_t &writeIndex, size_t &framesLeft);
  /// @note Returns after the first boundary.
  void
  renderInterpolated(DSPAudioBuffer &output, size_t &writeIndex, size_t &framesLeft, double rate);
  /// How many output frames, up to `maxFrames`, `interpolateBlock` can render from here without
  /// leaving the range.
  [[nodiscard]] size_t framesInBlock(double rate, size_t maxFrames) const;
  void interpolateBlock(DSPAudioBuffer &output, size_t writeIndex, size_t frames, double rate);
};

} // namespace audioapi
