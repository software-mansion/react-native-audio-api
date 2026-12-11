#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/sources/AudioBufferBaseSourceNode.h>

#include <audioapi/core/sources/buffer/SingleBufferProcessor.h>
#include <cstddef>
#include <memory>
#include <optional>

namespace audioapi {

class AudioParam;
struct AudioBufferSourceOptions;

class AudioBufferSourceNode : public AudioBufferBaseSourceNode {
 public:
  explicit AudioBufferSourceNode(
      const std::shared_ptr<BaseAudioContext> &context,
      const AudioBufferSourceOptions &options);

  /// @note Audio Thread only
  void setLoop(bool loop);

  /// @note Audio Thread only
  void setLoopSkip(bool loopSkip);

  /// @note Audio Thread only
  void setLoopStart(double loopStart);

  /// @note Audio Thread only
  void setLoopEnd(double loopEnd);
  [[nodiscard]] double getLoopEnd() const {
    return loopEnd_;
  }

  /// @param disposer Destroys the replaced buffers off the audio thread.
  /// @note Audio Thread only
  void setBuffer(
      const std::shared_ptr<AudioBuffer> &buffer,
      const std::shared_ptr<DSPAudioBuffer> &audioBuffer,
      utils::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  using AudioScheduledSourceNode::start;
  /// @note Audio Thread only
  void start(double when, double offset, double duration = -1);

  void assignOnLoopEndedCallbackId(uint64_t callbackId);

 protected:
  [[nodiscard]] double getCurrentPosition() const final;

  bool isEmpty() const final;

  void disposeSpentBuffers(utils::Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) final;

  void runBufferProcessor(
      const std::shared_ptr<DSPAudioBuffer> &processingBuffer,
      size_t startOffset,
      size_t offsetLength,
      float playbackRate,
      bool interpolate) final;

 private:
  // Looping related properties
  bool loop_;
  bool loopSkip_;
  double loopStart_;
  double loopEnd_;

  // User provided buffer
  std::shared_ptr<AudioBuffer> buffer_;
  /// start() arguments in seconds, which only become frames at the buffer's own sample rate.
  struct StartArguments {
    double offset;
    std::optional<double> duration;
  };
  std::optional<StartArguments> startAwaitingBuffer_;

  void applyStartToBuffer();

  EventCaller<AudioEvent::LOOP_ENDED> onLoopEndedEvent_;
  void sendOnLoopEndedEvent();

  double getVirtualStartFrame(float sampleRate) const;
  double getVirtualEndFrame(float sampleRate);

  std::unique_ptr<SingleBufferProcessor> processor_;
};

} // namespace audioapi
