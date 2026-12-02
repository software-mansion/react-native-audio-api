#pragma once

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/AudioBufferBaseSourceNode.h>
#include <audioapi/utils/AudioBuffer.hpp>

#include <audioapi/core/utils/buffer/QueueBufferProcessor.h>
#include <cstddef>
#include <list>
#include <memory>

namespace audioapi {

class AudioParam;
struct BaseAudioBufferSourceOptions;

class AudioBufferQueueSourceNode : public AudioBufferBaseSourceNode {
 public:
  explicit AudioBufferQueueSourceNode(
      const std::shared_ptr<BaseAudioContext> &context,
      const BaseAudioBufferSourceOptions &options);

  void start(double when) override;
  /// @note Audio Thread only
  void start(double when, double offset);

  /// @note Audio Thread only
  void enqueueBuffer(
      const std::shared_ptr<AudioBuffer> &buffer,
      size_t bufferId,
      const std::shared_ptr<AudioBuffer> &tailBuffer);

  /// @note Audio Thread only
  void dequeueBuffer(BaseAudioContext &context, size_t bufferId);
  /// @note Audio Thread only
  void clearBuffers(BaseAudioContext &context);

  /// @note Audio Thread only
  void disable(BaseAudioContext &context) override;

  void assignOnBufferEndedCallbackId(uint64_t callbackId);

  /// @brief Replaces the output buffer with one of `outputChannelNumber`
  /// channels. Happens once, when the first buffer is enqueued.
  /// @note Audio Thread only
  void resizeOutputBuffer(const BaseAudioContext &context, int outputChannelNumber);

 protected:
  [[nodiscard]] double getCurrentPosition(const RenderQuantum &quantum) const override;

  void sendOnBufferEndedEvent(size_t bufferId, bool isLastBufferInQueue);

  bool isEmpty() const final;

  bool endsWhenStartedEmpty() const final;

  void runBufferProcessor(
      const RenderQuantum &quantum,
      const std::shared_ptr<DSPAudioBuffer> &processingBuffer,
      size_t startOffset,
      size_t offsetLength,
      float playbackRate,
      bool interpolate) final;

 private:
  // User provided buffers
  std::list<std::pair<size_t, std::shared_ptr<AudioBuffer>>> buffers_;

  bool addExtraTailFrames_ = false;
  std::shared_ptr<AudioBuffer> tailBuffer_;

  double playedBuffersDuration_ = 0;

  EventCaller<AudioEvent::BUFFER_ENDED> onBufferEndedEvent_;

  std::unique_ptr<QueueBufferProcessor> processor_;
};

} // namespace audioapi
