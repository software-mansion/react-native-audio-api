#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/effects/BiquadFilterNode.h>
#include <audioapi/core/types/BiquadFilterType.h>
#include <audioapi/jsi/HostObjects/AudioParamHostObject.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/effects/BiquadFilterNodeHostObject.h>
#include <audioapi/jsi/HostObjects/utils/JsEnumParser.h>
#include <audioapi/jsi/JsiUtils.h>
#include <audioapi/types/NodeOptions.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace audioapi {

BiquadFilterNodeHostObject::BiquadFilterNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const BiquadFilterOptions &options)
    : AudioNodeHostObject(
          context,
          std::make_unique<BiquadFilterNode>(context->getSampleRate(), options),
          options),
      biquadFilterNode_(typedAudioNode<BiquadFilterNode>(node_)),
      type_(options.type) {
  frequencyParam_ = std::make_shared<AudioParamHostObject>(
      context_, node_, biquadFilterNode_->getFrequencyParam());
  detuneParam_ =
      std::make_shared<AudioParamHostObject>(context_, node_, biquadFilterNode_->getDetuneParam());
  QParam_ = std::make_shared<AudioParamHostObject>(context_, node_, biquadFilterNode_->getQParam());
  gainParam_ =
      std::make_shared<AudioParamHostObject>(context_, node_, biquadFilterNode_->getGainParam());

  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(BiquadFilterNodeHostObject, frequency),
      JSI_EXPORT_PROPERTY_GETTER(BiquadFilterNodeHostObject, detune),
      JSI_EXPORT_PROPERTY_GETTER(BiquadFilterNodeHostObject, Q),
      JSI_EXPORT_PROPERTY_GETTER(BiquadFilterNodeHostObject, gain),
      JSI_EXPORT_PROPERTY_GETTER(BiquadFilterNodeHostObject, type));

  addSetters(JSI_EXPORT_PROPERTY_SETTER(BiquadFilterNodeHostObject, type));

  addFunctions(JSI_EXPORT_FUNCTION(BiquadFilterNodeHostObject, getFrequencyResponse));
}

JSI_PROPERTY_GETTER_IMPL(BiquadFilterNodeHostObject, frequency) {
  return jsi::Object::createFromHostObject(runtime, frequencyParam_);
}

JSI_PROPERTY_GETTER_IMPL(BiquadFilterNodeHostObject, detune) {
  return jsi::Object::createFromHostObject(runtime, detuneParam_);
}

JSI_PROPERTY_GETTER_IMPL(BiquadFilterNodeHostObject, Q) {
  return jsi::Object::createFromHostObject(runtime, QParam_);
}

JSI_PROPERTY_GETTER_IMPL(BiquadFilterNodeHostObject, gain) {
  return jsi::Object::createFromHostObject(runtime, gainParam_);
}

JSI_PROPERTY_GETTER_IMPL(BiquadFilterNodeHostObject, type) {
  return jsi::String::createFromUtf8(runtime, js_enum_parser::filterTypeToString(type_));
}

JSI_PROPERTY_SETTER_IMPL(BiquadFilterNodeHostObject, type) {
  const auto typeStr = value.toString(runtime).utf8(runtime);

  BiquadFilterType parsedType;
  try {
    parsedType = js_enum_parser::filterTypeFromString(typeStr);
  } catch (const std::invalid_argument &) {
    // WebIDL coerces non-strings (e.g. 99 → "99"); unknown enum values are ignored.
    return;
  }

  auto handle = node_->handle;
  auto event = [handle, node = biquadFilterNode_, type = parsedType](BaseAudioContext &) {
    node->setType(type);
  };
  context_->scheduleAudioEvent(std::move(event));
  type_ = parsedType;
}

JSI_HOST_FUNCTION_IMPL(BiquadFilterNodeHostObject, getFrequencyResponse) {
  auto frequencies = jsiutils::typedArrayElements<float>(runtime, args[0]);
  auto magResponseOut = jsiutils::typedArrayElements<float>(runtime, args[1]);
  auto phaseResponseOut = jsiutils::typedArrayElements<float>(runtime, args[2]);

  biquadFilterNode_->getFrequencyResponse(
      frequencies.data(),
      magResponseOut.data(),
      phaseResponseOut.data(),
      std::min({frequencies.size(), magResponseOut.size(), phaseResponseOut.size()}),
      type_);

  return jsi::Value::undefined();
}

} // namespace audioapi
