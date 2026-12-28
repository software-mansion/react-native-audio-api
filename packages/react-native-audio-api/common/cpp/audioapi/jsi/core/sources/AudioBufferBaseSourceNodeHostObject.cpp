#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/AudioBufferBaseSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/dsp/WsolaStretcher.h>
#include <audioapi/jsi/core/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/core/param/AudioParamHostObject.h>
#include <audioapi/jsi/core/sources/AudioBufferBaseSourceNodeHostObject.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/UnitConversion.h>

#include <memory>
#include <string>
#include <utility>

namespace audioapi {

AudioBufferBaseSourceNodeHostObject::AudioBufferBaseSourceNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    std::unique_ptr<AudioNode> node,
    const BaseAudioBufferSourceOptions &options)
    : AudioScheduledSourceNodeHostObject(context, std::move(node), options),
      bufferBaseSourceNode_(typedAudioNode<AudioBufferBaseSourceNode>(node_)),
      onpositionchangedInterval_(options.onpositionchangedInterval),
      pitchCorrection_(options.pitchCorrection) {
  detuneParam_ = std::make_shared<AudioParamHostObject>(
      context_, node_, bufferBaseSourceNode_->getDetuneParam());
  playbackRateParam_ = std::make_shared<AudioParamHostObject>(
      context_, node_, bufferBaseSourceNode_->getPlaybackRateParam());

  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferBaseSourceNodeHostObject, detune),
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferBaseSourceNodeHostObject, playbackRate),
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferBaseSourceNodeHostObject, onpositionchangedInterval));

  addSetters(
      JSI_EXPORT_PROPERTY_SETTER(AudioBufferBaseSourceNodeHostObject, onpositionchanged),
      JSI_EXPORT_PROPERTY_SETTER(AudioBufferBaseSourceNodeHostObject, onpositionchangedInterval));

  addFunctions(
      JSI_EXPORT_FUNCTION(AudioBufferBaseSourceNodeHostObject, getInputLatency),
      JSI_EXPORT_FUNCTION(AudioBufferBaseSourceNodeHostObject, getOutputLatency));
}

AudioBufferBaseSourceNodeHostObject::~AudioBufferBaseSourceNodeHostObject() {
  bufferBaseSourceNode_->assignOnPositionChangedCallbackId(0);
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferBaseSourceNodeHostObject, detune) {
  return jsi::Object::createFromHostObject(runtime, detuneParam_);
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferBaseSourceNodeHostObject, playbackRate) {
  return jsi::Object::createFromHostObject(runtime, playbackRateParam_);
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferBaseSourceNodeHostObject, onpositionchangedInterval) {
  return {onpositionchangedInterval_};
}

JSI_PROPERTY_SETTER_IMPL(AudioBufferBaseSourceNodeHostObject, onpositionchanged) {
  bufferBaseSourceNode_->assignOnPositionChangedCallbackId(
      std::stoull(value.getString(runtime).utf8(runtime)));
}

JSI_PROPERTY_SETTER_IMPL(AudioBufferBaseSourceNodeHostObject, onpositionchangedInterval) {
  auto handle = node_->handle;
  auto interval = static_cast<int>(value.getNumber());

  auto event = [handle, node = bufferBaseSourceNode_, interval](BaseAudioContext &) {
    node->setOnPositionChangedInterval(interval);
  };

  context_->scheduleAudioEvent(std::move(event));
  onpositionchangedInterval_ = interval;
}

JSI_HOST_FUNCTION_IMPL(AudioBufferBaseSourceNodeHostObject, getInputLatency) {
  return {inputLatency_};
}

JSI_HOST_FUNCTION_IMPL(AudioBufferBaseSourceNodeHostObject, getOutputLatency) {
  return {outputLatency_};
}

void AudioBufferBaseSourceNodeHostObject::initStretch(int channelCount, float sampleRate) {
  if (stretchHasBeenInit_) {
    return;
  }
  stretchHasBeenInit_ = true;

  inputLatency_ = millisecondsToSeconds(dsp::WsolaStretcher::INPUT_LATENCY_MS);
  outputLatency_ = millisecondsToSeconds(dsp::WsolaStretcher::OUTPUT_LATENCY_MS);

  auto playbackRateBuffer = std::make_shared<DSPAudioBuffer>(
      dsp::WsolaStretcher::MAX_PLAYBACK_RATE * RENDER_QUANTUM_SIZE, channelCount, sampleRate);

  bufferBaseSourceNode_->initStretch(
      static_cast<size_t>(channelCount), sampleRate, playbackRateBuffer);
}

} // namespace audioapi
