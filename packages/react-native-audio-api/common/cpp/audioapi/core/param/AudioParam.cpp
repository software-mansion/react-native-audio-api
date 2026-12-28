#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/param/RenderParamEvent.h>
#include <audioapi/core/types/ChannelInterpretation.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

namespace audioapi {

AudioParam::AudioParam(
    float defaultValue,
    float minValue,
    float maxValue,
    float sampleRate,
    std::optional<float> initialValue)
    : GeneralizedAudioParam(minValue, maxValue, sampleRate),
      value_(clampToNominalRange(initialValue.value_or(defaultValue))),
      defaultValue_(defaultValue),
      sampleRate_(sampleRate),
      eventRenderQueue_(initialValue.value_or(defaultValue), sampleRate),
      inputBuffer_(std::make_shared<DSPAudioBuffer>(RENDER_QUANTUM_SIZE, 1, sampleRate)) {}

float AudioParam::getValueAtTimeUnmodulated(double time) {
  auto value = eventRenderQueue_.computeValueAtTime(time);
  if (!value.has_value()) {
    return value_.load(std::memory_order_relaxed);
  }
  setValue(value.value());
  return value.value();
}

void AudioParam::setValueAtTime(float value, double startTime) {
  this->updateQueue(RenderParamEvent::setValue(value, startTime));
}

void AudioParam::linearRampToValueAtTime(float value, double endTime) {
  this->updateQueue(RenderParamEvent::linearRamp(value, endTime));
}

void AudioParam::exponentialRampToValueAtTime(float value, double endTime) {
  this->updateQueue(RenderParamEvent::exponentialRamp(value, endTime));
}

void AudioParam::setTargetAtTime(float target, double startTime, double timeConstant) {
  this->updateQueue(RenderParamEvent::setTarget(target, startTime, timeConstant));
}

void AudioParam::setValueCurveAtTime(
    const std::shared_ptr<AudioArray> &values,
    double startTime,
    double duration) {
  this->updateQueue(RenderParamEvent::valueCurve(values, startTime, duration));
}

void AudioParam::cancelScheduledValues(double cancelTime) {
  eventRenderQueue_.cancelScheduledValues(cancelTime);
}

void AudioParam::cancelAndHoldAtTime(double cancelTime) {
  eventRenderQueue_.cancelAndHoldAtTime(cancelTime);
}

void AudioParam::setModulation(const std::vector<const DSPAudioBuffer *> &inputs) {
  inputBuffer_->zero();
  for (const DSPAudioBuffer *input : inputs) {
    inputBuffer_->sum(*input, ChannelInterpretation::SPEAKERS);
  }
  modulated_ = !inputs.empty();
}

std::shared_ptr<DSPAudioBuffer> AudioParam::processARateParam(const RenderQuantum &quantum) {
  if (aRateCacheHit(quantum)) {
    return outputBuffer_;
  }

  const auto values = outputBuffer_->getChannel(0)->span().first(quantum.frames);
  const double quantumEndTime =
      timeOfFrame(quantum.startFrame + static_cast<size_t>(quantum.frames));
  if (eventRenderQueue_.isSettledBetween(quantum.startTime, quantumEndTime)) {
    std::ranges::fill(values, getValueAtTimeUnmodulated(quantum.startTime));
  } else if (eventRenderQueue_.renderCurve(quantum.startFrame, values)) {
    setValue(values.back());
  } else {
    for (size_t i = 0; i < values.size(); ++i) {
      values[i] = getValueAtTimeUnmodulated(timeOfFrame(quantum.startFrame + i));
    }
  }

  const auto modulation = inputBuffer_->getChannel(0)->span();
  const float defaultValue = defaultValue_;
  for (size_t i = 0; i < values.size(); ++i) {
    const float value = values[i] + modulation[i];
    values[i] = std::isnan(value) ? defaultValue : value;
  }

  inputBuffer_->zero();
  modulated_ = false;

  finalizeARate(quantum);
  return outputBuffer_;
}

std::optional<float> AudioParam::settledValueAt(const RenderQuantum &quantum) {
  // A processARateParam already run for this quantum consumed the modulation flag.
  const bool aRateProcessedThisQuantum =
      processedARateKey_.has_value() && processedARateKey_->second == quantum.startFrame;
  if (modulated_ || aRateProcessedThisQuantum) {
    return std::nullopt;
  }

  const double quantumEndTime =
      timeOfFrame(quantum.startFrame + static_cast<size_t>(quantum.frames));
  if (!eventRenderQueue_.isSettledBetween(quantum.startTime, quantumEndTime)) {
    return std::nullopt;
  }

  // Same add as the a-rate path with zero modulation, which turns -0 into +0.
  return clampToNominalRange(0.0f + getValueAtTimeUnmodulated(quantum.startTime));
}

float AudioParam::processKRateParam(const RenderQuantum &quantum) {
  if (kRateCacheHit(quantum)) {
    return cachedKRateValue_;
  }

  // Block-rate value plus the first sample of modulation. An unmodulated input buffer is all zeros
  // already, so it is neither read nor cleared.
  float modulation = 0.0f;
  if (modulated_) {
    modulation = inputBuffer_->getChannel(0)->span()[0];
    inputBuffer_->zero();
    modulated_ = false;
  }
  float raw = replaceNaNWithDefault(modulation + getValueAtTimeUnmodulated(quantum.startTime));

  return finalizeKRate(raw, quantum);
}

} // namespace audioapi
