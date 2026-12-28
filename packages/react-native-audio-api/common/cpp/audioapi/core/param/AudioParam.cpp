#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/param/ParamRenderEventFactory.h>
#include <audioapi/core/types/ChannelInterpretation.h>
#include <audioapi/dsp/VectorMath.h>

#include <memory>
#include <vector>

namespace audioapi {

AudioParam::AudioParam(float defaultValue, float minValue, float maxValue, float sampleRate)
    : GeneralizedAudioParam(minValue, maxValue, sampleRate),
      value_(defaultValue),
      defaultValue_(defaultValue),
      sampleRate_(sampleRate),
      eventRenderQueue_(defaultValue, sampleRate),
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
  this->updateQueue(ParamRenderEventFactory::createSetValueEvent(value, startTime));
}

void AudioParam::linearRampToValueAtTime(float value, double endTime) {
  this->updateQueue(ParamRenderEventFactory::createLinearRampEvent(value, endTime));
}

void AudioParam::exponentialRampToValueAtTime(float value, double endTime) {
  this->updateQueue(ParamRenderEventFactory::createExponentialRampEvent(value, endTime));
}

void AudioParam::setTargetAtTime(float target, double startTime, double timeConstant) {
  this->updateQueue(ParamRenderEventFactory::createSetTargetEvent(target, startTime, timeConstant));
}

void AudioParam::setValueCurveAtTime(
    const std::shared_ptr<AudioArray> &values,
    size_t length,
    double startTime,
    double duration) {
  this->updateQueue(
      ParamRenderEventFactory::createSetValueCurveEvent(values, length, startTime, duration));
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

  // Read modulation from input buffer (filled by BridgeNode if connected, otherwise zeros)
  auto inputData = inputBuffer_->getChannel(0)->span();
  auto outputData = outputBuffer_->getChannel(0)->span();

  const double quantumEndTime =
      timeOfFrame(quantum.startFrame + static_cast<size_t>(quantum.frames));
  if (eventRenderQueue_.isSettledBetween(quantum.startTime, quantumEndTime)) {
    float value = getValueAtTimeUnmodulated(quantum.startTime);
    dsp::addScalar(inputData.data(), value, outputData.data(), quantum.frames);
    if (modulated_) {
      for (int i = 0; i < quantum.frames; i++) {
        outputData[i] = replaceNaNWithDefault(outputData[i]);
      }
    }
  } else {
    for (int i = 0; i < quantum.frames; i++) {
      const double frameTime = timeOfFrame(quantum.startFrame + static_cast<size_t>(i));
      outputData[i] = replaceNaNWithDefault(inputData[i] + getValueAtTimeUnmodulated(frameTime));
    }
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
