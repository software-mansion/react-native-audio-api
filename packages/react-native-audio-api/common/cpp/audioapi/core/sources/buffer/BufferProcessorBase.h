#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/buffer/BufferProcessingDirection.h>
#include <audioapi/dsp/AudioUtils.h>
#include <audioapi/utils/Macros.h>
#include <cstddef>
#include <limits>
#include <memory>

namespace audioapi {

/// @brief Struct to hold the state of the buffer cursor during processing.
struct CursorState {
  size_t index = 0;
  size_t nextIndex = 0;
  float factor = 0.0f;
  bool atEndOfBuffer = false;
  bool isCrossBuffer = false;
};

/// @brief The frames that can be interpolated as one block, without going through `advance()`.
struct BlockRange {
  size_t start = 0;
  /// One past the last frame.
  size_t end = 0;
  /// How many buffer frames may still be played, in either direction.
  double frameBudget = std::numeric_limits<double>::infinity();
};

/// @brief Abstract base class for processing audio buffers, handling position tracking, looping, and interpolation logic.
class BufferProcessorBase {
 public:
  virtual ~BufferProcessorBase() = default;
  DELETE_COPY_AND_MOVE(BufferProcessorBase);

  /// @brief Process the audio buffer, applying looping and interpolation as needed.
  /// @param output The output buffer to write processed audio into.
  /// @param writeIndex The starting index in the output buffer to write to.
  /// @param framesLeft The number of frames left to process in this block.
  /// @param rate The playback rate, which may affect processing direction and interpolation.
  /// @param interpolate Whether to apply interpolation when processing.
  /// @param outputSampleRate Rate the output is rendered at. Source buffers with a
  /// different rate are resampled to it.
  /// @note Audio Thread only
  void process(
      DSPAudioBuffer &output,
      size_t writeIndex,
      size_t framesLeft,
      double rate,
      bool interpolate,
      float outputSampleRate);

  /// @brief Get the current position of the buffer cursor.
  /// @return The current position in frames.
  [[nodiscard]] double getPosition() const {
    return position_;
  }

  /// @brief Set the current position of the buffer cursor.
  void setPosition(double position) {
    position_ = position;
  }

  [[nodiscard]] virtual bool atBoundary() const = 0;
  [[nodiscard]] virtual bool shouldStop() const = 0;

 protected:
  BufferProcessorBase() = default;

  virtual CursorState advance(double rate) = 0;
  virtual void consume(size_t frames) = 0;
  [[nodiscard]] virtual BlockRange blockRange() const = 0;
  /// Counts played buffer frames against the budget, for a processor that has one.
  virtual void spendFrameBudget(double /* frames */) {}
  [[nodiscard]] virtual size_t remainingInContiguousBlock() const = 0;
  [[nodiscard]] virtual size_t currentIndex() const = 0;
  /// True when the read cursor sits between two frames (block copies would truncate it).
  /// @note Audio Thread only
  [[nodiscard]] virtual bool hasFractionalPosition() const {
    return false;
  }
  [[nodiscard]] virtual std::shared_ptr<const AudioBuffer> getBuffer() const = 0;
  [[nodiscard]] virtual std::shared_ptr<const AudioBuffer> getNextBuffer() const = 0;
  virtual void handleBoundary() = 0;

  double position_ = 0;
  BufferProcessingDirection direction_ = BufferProcessingDirection::FORWARD;

 private:
  void setProcessingDirection(double rate);

  /// @note Audio Thread only
  void renderBlock(DSPAudioBuffer &output, size_t &writeIndex, size_t &framesLeft);

  /// @note Audio Thread only
  /// @note Returns after the first boundary, the only place the current buffer can change.
  void renderInterpolated(
      DSPAudioBuffer &output,
      const AudioBuffer &currentBuffer,
      size_t &writeIndex,
      size_t &framesLeft,
      double rate);

  /// How many output frames, up to `maxFrames`, `interpolateBlock` can render from the cursor
  /// without leaving `blockRange()`.
  [[nodiscard]] size_t framesInBlock(double rate, size_t maxFrames) const;

  /// @note Audio Thread only
  void interpolateBlock(
      DSPAudioBuffer &output,
      const AudioBuffer &source,
      size_t writeIndex,
      size_t frames,
      double rate);

  [[nodiscard]] bool shouldProcessFurther();
};

} // namespace audioapi
