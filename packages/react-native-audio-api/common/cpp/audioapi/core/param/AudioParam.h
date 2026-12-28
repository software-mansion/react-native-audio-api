#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/param/GeneralizedAudioParam.h>
#include <audioapi/core/param/ParamEventType.h>
#include <audioapi/core/param/ParamRenderQueue.h>
#include <audioapi/core/param/RenderParamEvent.h>

#include <atomic>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace audioapi {

/// @brief A Web Audio API parameter that accepts graph modulation.
///
/// A @c BridgeNode hands over modulation through @c setModulation. Processing adds that
/// modulation to the intrinsic automation value, clamps the final result, and
/// clears the buffer so disconnected inputs cannot leave stale modulation.
/// Calls served from the base-class cache return before consuming the buffer.
class AudioParam : public GeneralizedAudioParam {
 public:
  /// @param defaultValue The spec's default for this param, whatever the node's options say.
  /// @param initialValue The value from the node's options; `defaultValue` when there is none.
  explicit AudioParam(
      float defaultValue,
      float minValue,
      float maxValue,
      float sampleRate,
      std::optional<float> initialValue = std::nullopt);

  /// @note JS Thread only
  /// @return the cached value from last @c processKRateParam() / last sample of last
  /// @c processARateParam().
  [[nodiscard]] float getValue() const noexcept {
    return value_.load(std::memory_order_relaxed);
  }

  [[nodiscard]] float getDefaultValue() const noexcept {
    return defaultValue_;
  }

  void setValue(float value) {
    value_.store(clampToNominalRange(value), std::memory_order_release);
  }

  /// @note Audio Thread only
  void setValueAtTime(float value, double startTime);

  /// @note Audio Thread only
  void linearRampToValueAtTime(float value, double endTime);

  /// @note Audio Thread only
  void exponentialRampToValueAtTime(float value, double endTime);

  /// @note Audio Thread only
  void setTargetAtTime(float target, double startTime, double timeConstant);

  /// @note Audio Thread only
  void
  setValueCurveAtTime(const std::shared_ptr<AudioArray> &values, double startTime, double duration);

  /// @note Audio Thread only
  void cancelScheduledValues(double cancelTime);

  /// @note Audio Thread only
  void cancelAndHoldAtTime(double cancelTime);

  /// @brief Mixes the outputs connected to this param into its modulation for this quantum,
  /// replacing any that was not consumed.
  /// @note Audio Thread only
  void setModulation(const std::vector<const DSPAudioBuffer *> &inputs);

  /// @brief This quantum's clamped value, or nullopt unless it is constant across the quantum.
  /// @note Audio Thread only
  [[nodiscard]] std::optional<float> settledValueAt(const RenderQuantum &quantum);

  /// @note Audio Thread only
  /// @note Add BridgeNode modulation from @c inputBuffer_ on top of the automated value,
  /// clamp, cache, then zero @c inputBuffer_. Idempotent for the same args.
  std::shared_ptr<DSPAudioBuffer> processARateParam(const RenderQuantum &quantum) final;

  /// @note Audio Thread only
  /// @note Add BridgeNode modulation from @c inputBuffer_ on top of the automated value,
  /// clamp, cache, then zero @c inputBuffer_. Idempotent for the same args.
  float processKRateParam(const RenderQuantum &quantum) final;

 private:
  std::atomic<float> value_;
  float defaultValue_;
  const float sampleRate_;

  ParamRenderQueue eventRenderQueue_;

  // Written only together with modulated_, by setModulation() and the process functions.
  std::shared_ptr<DSPAudioBuffer> inputBuffer_;
  // While false, inputBuffer_ is all zeros.
  bool modulated_ = false;

  /// @brief Update the parameter queue with a new event.
  /// @param event The new event to add to the queue.
  /// @note Resolves the event's startValue and startTime based on neighboring events,
  // and adjusts neighboring events to maintain the invariant of non-overlapping events in the queue.
  void updateQueue(RenderParamEvent &&event) {
    eventRenderQueue_.push(std::move(event));
  }

  /// @note Audio Thread only. @c eventRenderQueue_ is unsynchronized and must
  /// not be accessed from another thread. When automation is active, this also
  /// updates @c value_ so JavaScript @c getValue() observes the latest intrinsic
  /// sample; BridgeNode modulation is applied only by @c processKRateParam /
  /// @c processARateParam.
  float getValueAtTimeUnmodulated(double time);

  [[nodiscard]] double timeOfFrame(size_t frame) const noexcept {
    return static_cast<double>(frame) / sampleRate_;
  }

  /// @brief The spec replaces a NaN computed value with @c defaultValue_ before clamping.
  [[nodiscard]] float replaceNaNWithDefault(float computedValue) const noexcept {
    return std::isnan(computedValue) ? defaultValue_ : computedValue;
  }
};

} // namespace audioapi
