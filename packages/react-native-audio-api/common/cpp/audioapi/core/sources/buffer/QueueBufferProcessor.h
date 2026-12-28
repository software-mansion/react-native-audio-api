#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/buffer/BufferProcessorBase.h>

#include <audioapi/utils/FatFunction.hpp>
#include <cstddef>
#include <list>
#include <memory>
#include <utility>

namespace audioapi {

inline constexpr size_t ON_BUFFER_CONSUMED_CALLBACK_SIZE = 64;

using BufferQueue = std::list<std::pair<size_t, std::shared_ptr<AudioBuffer>>>;

using OnBufferConsumed = FatFunction<
    ON_BUFFER_CONSUMED_CALLBACK_SIZE,
    void(size_t &, const std::shared_ptr<AudioBuffer> &, bool &, bool &)>;

/// @brief Buffer processor that handles a queue of audio buffers.
class QueueBufferProcessor : public BufferProcessorBase {
 public:
  explicit QueueBufferProcessor(BufferQueue *buffers, OnBufferConsumed onBufferConsumed = {});

  /// @brief Arm an in-place tail buffer. When the main queue would drain during
  /// processing, handleBoundary() appends this tail instead of stopping.
  void setPendingTail(std::shared_ptr<AudioBuffer> tailBuffer) {
    pendingTailBuffer_ = std::move(tailBuffer);
  }

  /// @brief Check if the pending tail buffer has been consumed.
  /// @return True if the tail buffer has been consumed, false otherwise.
  [[nodiscard]] bool didConsumeTail() const {
    return tailConsumed_;
  }

  /// @brief The buffers played through since the last call, still owned so that the caller
  /// decides on which thread they are freed.
  [[nodiscard]] BufferQueue takeConsumedBuffers() {
    return std::exchange(consumedBuffers_, {});
  }

  [[nodiscard]] bool atBoundary() const override;
  [[nodiscard]] bool shouldStop() const override;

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
  BufferQueue *buffers_;
  BufferQueue consumedBuffers_;
  OnBufferConsumed onBufferConsumed_;
  std::shared_ptr<AudioBuffer> pendingTailBuffer_ = nullptr;
  bool tailConsumed_ = false;
};

} // namespace audioapi
