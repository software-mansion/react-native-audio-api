#pragma once

#include <audioapi/core/sources/buffer/BufferProcessingDirection.h>
#include <audioapi/core/sources/buffer/BufferProcessorBase.h>

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/utils/FatFunction.hpp>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>

namespace audioapi {

inline constexpr size_t ON_LOOP_ENDED_CALLBACK_SIZE = 64;

using OnLoopEnded = FatFunction<ON_LOOP_ENDED_CALLBACK_SIZE, void()>;

/// @brief Buffer processor that handles a single audio buffer.
/// @note Before processing, the buffer, start frame, and end frame must be set. Looping can also be enabled if desired.
class SingleBufferProcessor : public BufferProcessorBase {
 public:
  explicit SingleBufferProcessor(OnLoopEnded onLoopEnded = {})
      : onLoopEnded_(std::move(onLoopEnded)) {}

  [[nodiscard]] bool atBoundary() const override;
  [[nodiscard]] bool shouldStop() const override;

  /// @brief Set the starting frame for processing.
  void setStartFrame(size_t startFrame) {
    startFrame_ = startFrame;
  }

  /// @brief Set the ending frame for processing.
  void setEndFrame(size_t endFrame) {
    endFrame_ = endFrame;
  }

  /// @brief Enable or disable looping for this buffer processor.
  void setLoop(bool loop) {
    loop_ = loop;
  }

  /// @brief Set the audio buffer to process.
  void setBuffer(std::shared_ptr<const AudioBuffer> buffer) {
    buffer_ = std::move(buffer);
  }

  /// @brief Limit playback to this many buffer frames, counted across loop iterations.
  /// @note A spent budget is a boundary the processor stops at, even when looping.
  void setFrameBudget(double frames) {
    frameBudget_ = frames;
  }

 protected:
  CursorState advance(double rate) override;
  void consume(size_t frames) override;
  [[nodiscard]] BlockRange blockRange() const override;
  [[nodiscard]] size_t remainingInContiguousBlock() const override;
  [[nodiscard]] size_t currentIndex() const override;
  /// @note Audio Thread only
  [[nodiscard]] bool hasFractionalPosition() const override;
  [[nodiscard]] std::shared_ptr<const AudioBuffer> getBuffer() const override;
  [[nodiscard]] std::shared_ptr<const AudioBuffer> getNextBuffer() const override;
  void handleBoundary() override;

 private:
  std::shared_ptr<const AudioBuffer> buffer_ = nullptr;
  OnLoopEnded onLoopEnded_;
  bool loop_ = false;
  size_t startFrame_ = 0;
  size_t endFrame_ = 0;
  /// Fractional, because interpolated playback spends `|rate|` buffer frames per output frame.
  std::optional<double> frameBudget_;

  [[nodiscard]] bool isFrameBudgetSpent() const {
    return frameBudget_ && *frameBudget_ <= 0.0;
  }

  void spendFrameBudget(double frames) {
    if (frameBudget_) {
      *frameBudget_ -= frames;
    }
  }
};

} // namespace audioapi
