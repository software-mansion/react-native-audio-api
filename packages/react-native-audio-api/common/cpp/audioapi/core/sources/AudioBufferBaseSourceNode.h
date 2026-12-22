#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/param/CompositeAudioParam.hpp>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/sources/PositionChangedDispatcher.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/WsolaStretcher.h>
#include <audioapi/utils/concurrency/Disposer.hpp>

#include <cmath>
#include <cstdint>
#include <memory>

namespace audioapi {

class AudioParam;
class BufferProcessorBase;
struct BaseAudioBufferSourceOptions;

/// @see https://webaudio.github.io/web-audio-api/#computedplaybackrate
inline float combineComputedPlaybackRate(float playbackRate, float detune) {
  return playbackRate * std::pow(2.0f, detune / static_cast<float>(OCTAVE_RANGE));
}

class AudioBufferBaseSourceNode : public AudioScheduledSourceNode {
 public:
  explicit AudioBufferBaseSourceNode(
      const std::shared_ptr<BaseAudioContext> &context,
      const BaseAudioBufferSourceOptions &options);

  /// @note JS Thread only, and only while the node has no content yet
  void initStretch(
      size_t channelCount,
      float sampleRate,
      const std::shared_ptr<DSPAudioBuffer> &playbackRateBuffer);

  [[nodiscard]] std::shared_ptr<AudioParam> getDetuneParam() const;
  [[nodiscard]] std::shared_ptr<AudioParam> getPlaybackRateParam() const;

  /// @note Audio Thread only
  void setOnPositionChangedInterval(int interval);

  void assignOnPositionChangedCallbackId(uint64_t callbackId);

 protected:
  // internal helper
  double vReadIndex_;

  void processNode(const RenderQuantum &quantum) final;
  void advanceWithoutRender(const RenderQuantum &quantum) final;

  /// @brief Hands the buffers the node no longer plays to `disposer`: the ones it played
  /// through, and all of them once it has finished.
  /// @note Audio Thread only, after every quantum the node renders, and once when it finishes
  /// without being rendered
  virtual void disposeSpentBuffers(Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) = 0;

  [[nodiscard]] virtual double getCurrentPosition() const = 0;

  virtual bool isEmpty() const = 0;

  /// @brief Whether a started source that is rendered while `isEmpty()` ends
  /// immediately instead of staying scheduled until content arrives.
  virtual bool endsWhenStartedEmpty() const {
    return true;
  }

  void runBufferProcessor(
      DSPAudioBuffer &output,
      size_t startOffset,
      size_t offsetLength,
      float playbackRate,
      bool interpolate);

  /// @brief Readies the processor for this quantum; the base then moves it to `vReadIndex_`.
  virtual BufferProcessorBase &prepareBufferProcessor(float playbackRate) = 0;

  /// @brief Reacts to where the processor stopped, once `vReadIndex_` has caught up with it.
  virtual void onBufferProcessed() = 0;

 private:
  // pitch correction parameters
  // late init to avoid unnecessary allocation when pitch correction is not used.
  const bool pitchCorrection_;
  dsp::WsolaStretcher wsolaStretcher_;
  std::shared_ptr<DSPAudioBuffer> playbackRateBuffer_;
  /// Silence still owed to the stretcher after the source runs dry, so the audio it
  /// buffers is played out instead of being cut off with the last real sample. This
  /// replaces padding the buffer itself, which would force a private copy per node.
  size_t stretchTailFramesLeft_ = 0;

  const std::shared_ptr<AudioParam> detuneParam_;
  const std::shared_ptr<AudioParam> playbackRateParam_;
  // Regular playback uses the spec-defined product; WSOLA needs playback rate
  // and detune independently to control speed and pitch.
  std::shared_ptr<CompositeAudioParam<combineComputedPlaybackRate>> computedPlaybackRateParam_;

  PositionChangedDispatcher positionChanged_;

  void processWithPitchCorrection(
      const RenderQuantum &quantum,
      const std::shared_ptr<DSPAudioBuffer> &processingBuffer);

  void processWithoutPitchCorrection(
      const RenderQuantum &quantum,
      const std::shared_ptr<DSPAudioBuffer> &processingBuffer);
};

} // namespace audioapi
