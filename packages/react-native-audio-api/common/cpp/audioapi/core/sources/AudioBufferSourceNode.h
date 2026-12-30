#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/param/CompositeAudioParam.hpp>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/sources/PositionChangedDispatcher.h>
#include <audioapi/core/sources/buffer/BufferProcessor.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/utils/concurrency/Disposer.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace audioapi {

class AudioParam;
struct AudioBufferSourceOptions;

class AudioBufferSourceNode : public AudioScheduledSourceNode {
 public:
  explicit AudioBufferSourceNode(
      const std::shared_ptr<BaseAudioContext> &context,
      const AudioBufferSourceOptions &options);

  /// @note JS Thread only, and only while the node has no content yet
  void enablePitchCorrection(size_t channelCount);

  [[nodiscard]] std::shared_ptr<AudioParam> getDetuneParam() const;
  [[nodiscard]] std::shared_ptr<AudioParam> getPlaybackRateParam() const;

  /// @note Audio Thread only
  void setLoop(bool loop);

  /// @note Audio Thread only
  void setLoopStart(double loopStart);

  /// @note Audio Thread only
  void setLoopEnd(double loopEnd);

  /// @param disposer Destroys the replaced buffers off the audio thread.
  /// @note Audio Thread only
  void setBuffer(
      const std::shared_ptr<AudioBuffer> &buffer,
      const std::shared_ptr<DSPAudioBuffer> &audioBuffer,
      Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  using AudioScheduledSourceNode::start;
  /// @note Audio Thread only
  void start(double when, double offset, double duration = -1);

  /// @note Audio Thread only
  void setOnPositionChangedInterval(int interval);

  void assignOnPositionChangedCallbackId(uint64_t callbackId);
  void assignOnLoopEndedCallbackId(uint64_t callbackId);

 protected:
  bool processParamsOnly(const RenderQuantum &quantum) final;
  void processNode(const RenderQuantum &quantum) final;
  void advanceWithoutRender(const RenderQuantum &quantum) final;

  [[nodiscard]] double getCurrentPosition() const;

  [[nodiscard]] bool isEmpty() const {
    return !bufferProcessor_.hasContent();
  }

 private:
  const bool pitchCorrection_;
  BufferProcessor bufferProcessor_;

  const std::shared_ptr<AudioParam> detuneParam_;
  const std::shared_ptr<AudioParam> playbackRateParam_;
  std::shared_ptr<CompositeAudioParam<applyDetune>> computedPlaybackRateParam_;

  /// start() arguments in seconds, which only become frames at the buffer's own sample rate.
  struct StartArguments {
    double offset;
    std::optional<double> duration;
  };
  std::optional<StartArguments> startAwaitingBuffer_;

  PositionChangedDispatcher positionChanged_;
  EventCaller<AudioEvent::LOOP_ENDED> onLoopEndedEvent_;

  void applyStartToBuffer();

  /// @brief Hands the buffer to `disposer` once the node has finished.
  void disposeSpentBuffer(Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  void processBuffer(const RenderQuantum &quantum);

  void sendLoopEndedEvents();
};

} // namespace audioapi
