#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/AudioBufferBaseSourceNode.h>

#include <audioapi/core/sources/buffer/QueueBufferProcessor.h>
#include <cstddef>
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

  /// @param disposer Destroys the removed buffer off the audio thread.
  /// @note Audio Thread only
  void dequeueBuffer(size_t bufferId, utils::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);
  /// @param disposer Destroys the removed buffers off the audio thread.
  /// @note Audio Thread only
  void clearBuffers(utils::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  void assignOnBufferEndedCallbackId(uint64_t callbackId);

  /// @brief Replaces the output buffer with one of `outputChannelNumber`
  /// channels. Happens once, when the first buffer is enqueued.
  /// @note Audio Thread only
  void resizeOutputBuffer(int outputChannelNumber);

 protected:
  [[nodiscard]] double getCurrentPosition() const override;

  void sendOnBufferEndedEvent(size_t bufferId, bool isLastBufferInQueue);

  bool isEmpty() const final;

  bool endsWhenStartedEmpty() const final;

  void disposeSpentBuffers(utils::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) final;

  void runBufferProcessor(
      const std::shared_ptr<DSPAudioBuffer> &processingBuffer,
      size_t startOffset,
      size_t offsetLength,
      float playbackRate,
      bool interpolate) final;

 private:
  // User provided buffers
  BufferQueue buffers_;

  bool addExtraTailFrames_ = false;
  std::shared_ptr<AudioBuffer> tailBuffer_;

  double playedBuffersDuration_ = 0;

  EventCaller<AudioEvent::BUFFER_ENDED> onBufferEndedEvent_;

  std::unique_ptr<QueueBufferProcessor> processor_;
};

} // namespace audioapi
