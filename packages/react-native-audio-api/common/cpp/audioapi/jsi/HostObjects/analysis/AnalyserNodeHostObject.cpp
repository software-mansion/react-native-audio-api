#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/analysis/AnalyserNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/analysis/AnalyserNodeHostObject.h>
#include <audioapi/jsi/JsiUtils.h>

#include <memory>

namespace audioapi {

AnalyserNodeHostObject::AnalyserNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const AnalyserOptions &options)
    : AudioNodeHostObject(
          context,
          std::make_unique<AnalyserNode>(context->getSampleRate(), options),
          options),
      analyserNode_(typedAudioNode<AnalyserNode>(node_)) {
  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(AnalyserNodeHostObject, fftSize),
      JSI_EXPORT_PROPERTY_GETTER(AnalyserNodeHostObject, minDecibels),
      JSI_EXPORT_PROPERTY_GETTER(AnalyserNodeHostObject, maxDecibels),
      JSI_EXPORT_PROPERTY_GETTER(AnalyserNodeHostObject, smoothingTimeConstant));

  addSetters(
      JSI_EXPORT_PROPERTY_SETTER(AnalyserNodeHostObject, fftSize),
      JSI_EXPORT_PROPERTY_SETTER(AnalyserNodeHostObject, minDecibels),
      JSI_EXPORT_PROPERTY_SETTER(AnalyserNodeHostObject, maxDecibels),
      JSI_EXPORT_PROPERTY_SETTER(AnalyserNodeHostObject, smoothingTimeConstant));

  addFunctions(
      JSI_EXPORT_FUNCTION(AnalyserNodeHostObject, getFloatFrequencyData),
      JSI_EXPORT_FUNCTION(AnalyserNodeHostObject, getByteFrequencyData),
      JSI_EXPORT_FUNCTION(AnalyserNodeHostObject, getFloatTimeDomainData),
      JSI_EXPORT_FUNCTION(AnalyserNodeHostObject, getByteTimeDomainData));
}

JSI_PROPERTY_GETTER_IMPL(AnalyserNodeHostObject, fftSize) {
  return {analyserNode_->getFFTSize()};
}

JSI_PROPERTY_GETTER_IMPL(AnalyserNodeHostObject, minDecibels) {
  return {analyserNode_->getMinDecibels()};
}

JSI_PROPERTY_GETTER_IMPL(AnalyserNodeHostObject, maxDecibels) {
  return {analyserNode_->getMaxDecibels()};
}

JSI_PROPERTY_GETTER_IMPL(AnalyserNodeHostObject, smoothingTimeConstant) {
  return {analyserNode_->getSmoothingTimeConstant()};
}

JSI_PROPERTY_SETTER_IMPL(AnalyserNodeHostObject, fftSize) {
  analyserNode_->setFFTSize(static_cast<int>(value.getNumber()));
}

JSI_PROPERTY_SETTER_IMPL(AnalyserNodeHostObject, minDecibels) {
  analyserNode_->setMinDecibels(static_cast<float>(value.getNumber()));
}

JSI_PROPERTY_SETTER_IMPL(AnalyserNodeHostObject, maxDecibels) {
  analyserNode_->setMaxDecibels(static_cast<float>(value.getNumber()));
}

JSI_PROPERTY_SETTER_IMPL(AnalyserNodeHostObject, smoothingTimeConstant) {
  analyserNode_->setSmoothingTimeConstant(static_cast<float>(value.getNumber()));
}

JSI_HOST_FUNCTION_IMPL(AnalyserNodeHostObject, getFloatFrequencyData) {
  auto data = jsiutils::typedArrayElements<float>(runtime, args[0]);

  analyserNode_->getFloatFrequencyData(data.data(), static_cast<int>(data.size()));

  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AnalyserNodeHostObject, getByteFrequencyData) {
  auto data = jsiutils::typedArrayElements<uint8_t>(runtime, args[0]);

  analyserNode_->getByteFrequencyData(data.data(), static_cast<int>(data.size()));

  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AnalyserNodeHostObject, getFloatTimeDomainData) {
  auto data = jsiutils::typedArrayElements<float>(runtime, args[0]);

  analyserNode_->getFloatTimeDomainData(data.data(), static_cast<int>(data.size()));

  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AnalyserNodeHostObject, getByteTimeDomainData) {
  auto data = jsiutils::typedArrayElements<uint8_t>(runtime, args[0]);

  analyserNode_->getByteTimeDomainData(data.data(), static_cast<int>(data.size()));

  return jsi::Value::undefined();
}

} // namespace audioapi
