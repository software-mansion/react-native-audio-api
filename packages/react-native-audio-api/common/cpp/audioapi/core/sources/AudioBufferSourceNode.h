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
      Disposer<DISPOSER_PAYLOAD_SIZE> &disposer);

  using AudioScheduledSourceNode::start;
  /// @note Audio Thread only
  void start(double when, double offset, double duration = -1);

  void assignOnLoopEndedCallbackId(uint64_t callbackId);

 protected:
  [[nodiscard]] double getCurrentPosition() const final;

  bool isEmpty() const final;

  void disposeSpentBuffers(Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) final;

  BufferProcessorBase &prepareBufferProcessor(float playbackRate) final;

  void onBufferProcessed() final;

  void onQuantumPlayed() final;

 private:
  // Looping related properties
  bool loop_;
  double loopStart_;
  double loopEnd_;
  /// Wraps that were read, but are still in the stretcher.
  int unheardLoops_ = 0;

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

  struct PlaybackPoint {
    double position;
    /// How many times playback wraps between here and `vReadIndex_`.
    int loops;
  };
  /// @brief Where the read was `contextFrames` ago.
  [[nodiscard]] PlaybackPoint pointBeforeRead(double contextFrames) const;
  /// @brief Has to come before every change of the loop: the audio that was read ahead follows the
  /// old one.
  void rereadAhead();

  double getVirtualStartFrame(float sampleRate) const;
  double getVirtualEndFrame(float sampleRate) const;

  std::unique_ptr<SingleBufferProcessor> processor_;
};

} // namespace audioapi
