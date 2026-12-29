#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/param/CompositeAudioParam.hpp>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/sources/PositionChangedDispatcher.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/WsolaStretcher.h>
#include <audioapi/utils/concurrency/Disposer.hpp>

#include <cstdint>
#include <memory>

namespace audioapi {

class AudioParam;
class BufferProcessorBase;
struct BaseAudioBufferSourceOptions;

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

  bool processParamsOnly(const RenderQuantum &quantum) final;
  void processNode(const RenderQuantum &quantum) final;
  void advanceWithoutRender(const RenderQuantum &quantum) final;

  /// @brief Hands the buffers the node no longer plays to `disposer`: the ones it played
  /// through, and all of them once it has finished.
  /// @note Audio Thread only, after every quantum the node renders, and once when it finishes
  /// without being rendered
  virtual void disposeSpentBuffers(Disposer<DISPOSER_PAYLOAD_SIZE> &disposer) = 0;

  [[nodiscard]] virtual double getCurrentPosition() const = 0;

  /// @brief Called after every quantum the node renders, before it can end.
  virtual void onQuantumPlayed() = 0;

  virtual bool isEmpty() const = 0;

  /// @brief Context-rate frames read from the source that are still in the stretcher, not heard yet.
  [[nodiscard]] double getStretcherHeldFrames() const {
    return stretcherHeldFrames_;
  }

  /// @brief Takes back what was read ahead but not used, for the caller to move `vReadIndex_` back.
  /// @return How many context-rate frames that is.
  size_t dropReadAhead();

  /// @return Number of frames rendered before the source ran out.
  size_t runBufferProcessor(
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
  double stretcherHeldFrames_ = 0.0;

  const std::shared_ptr<AudioParam> detuneParam_;
  const std::shared_ptr<AudioParam> playbackRateParam_;
  // Regular playback uses the spec-defined product; WSOLA needs playback rate
  // and detune independently to control speed and pitch.
  std::shared_ptr<CompositeAudioParam<applyDetune>> computedPlaybackRateParam_;

  PositionChangedDispatcher positionChanged_;

  void processWithPitchCorrection(
      const RenderQuantum &quantum,
      const std::shared_ptr<DSPAudioBuffer> &processingBuffer);

  /// @brief Reads the source into the stretcher until it holds `frames` that have not been heard
  /// and can render `outputFrames`.
  /// @return Whether the source ran out, so the stretcher holds everything that is left of it.
  bool readAhead(double frames, size_t outputFrames, float pitchFactor);

  /// @brief Moves the first `offsetLength` frames of `output` to `startOffset`, after silence.
  static void delayOutput(DSPAudioBuffer &output, size_t startOffset, size_t offsetLength);

  void processWithoutPitchCorrection(
      const RenderQuantum &quantum,
      const std::shared_ptr<DSPAudioBuffer> &processingBuffer);
};

} // namespace audioapi
