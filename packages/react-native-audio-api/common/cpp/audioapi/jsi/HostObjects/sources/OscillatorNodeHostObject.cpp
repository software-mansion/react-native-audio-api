#include <audioapi/jsi/HostObjects/sources/OscillatorNodeHostObject.h>
#include <audioapi/jsi/JsiUtils.h>

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/OscillatorNode.h>
#include <audioapi/core/types/EnumParser.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/effects/PeriodicWaveHostObject.h>
#include <audioapi/jsi/HostObjects/param/AudioParamHostObject.h>
#include <memory>
#include <utility>

namespace audioapi {

OscillatorNodeHostObject::OscillatorNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const OscillatorOptions &options)
    : AudioScheduledSourceNodeHostObject(
          context,
          std::make_unique<OscillatorNode>(context, options),
          options),
      oscillatorNode_(typedAudioNode<OscillatorNode>(node_)),
      type_(options.type) {
  frequencyParam_ =
      std::make_shared<AudioParamHostObject>(context_, node_, oscillatorNode_->getFrequencyParam());
  detuneParam_ =
      std::make_shared<AudioParamHostObject>(context_, node_, oscillatorNode_->getDetuneParam());

  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(OscillatorNodeHostObject, frequency),
      JSI_EXPORT_PROPERTY_GETTER(OscillatorNodeHostObject, detune),
      JSI_EXPORT_PROPERTY_GETTER(OscillatorNodeHostObject, type));

  addFunctions(JSI_EXPORT_FUNCTION(OscillatorNodeHostObject, setPeriodicWave));

  addSetters(JSI_EXPORT_PROPERTY_SETTER(OscillatorNodeHostObject, type));
}

JSI_PROPERTY_GETTER_IMPL(OscillatorNodeHostObject, frequency) {
  return jsi::Object::createFromHostObject(runtime, frequencyParam_);
}

JSI_PROPERTY_GETTER_IMPL(OscillatorNodeHostObject, detune) {
  return jsi::Object::createFromHostObject(runtime, detuneParam_);
}

JSI_PROPERTY_GETTER_IMPL(OscillatorNodeHostObject, type) {
  return jsiutils::toJsiValue(runtime, enum_parser::oscillatorTypeToString(type_));
}

JSI_HOST_FUNCTION_IMPL(OscillatorNodeHostObject, setPeriodicWave) {
  auto handle = node_->handle;
  auto periodicWave = args[0].getObject(runtime).getHostObject<PeriodicWaveHostObject>(runtime);

  auto event = [handle, node = oscillatorNode_, periodicWave = periodicWave->periodicWave_](
                   BaseAudioContext &context) mutable {
    node->setPeriodicWave(std::move(periodicWave), *context.getDisposer());
  };
  context_->scheduleAudioEvent(std::move(event));

  return jsi::Value::undefined();
}

JSI_PROPERTY_SETTER_IMPL(OscillatorNodeHostObject, type) {
  auto handle = node_->handle;
  auto type = enum_parser::oscillatorTypeFromString(value.asString(runtime).utf8(runtime));

  type_ = type;

  auto event = [handle, node = oscillatorNode_, type, wave = context_->getBasicWaveForm(type)](
                   BaseAudioContext &context) mutable {
    node->setType(type, std::move(wave), *context.getDisposer());
  };
  context_->scheduleAudioEvent(std::move(event));
}

} // namespace audioapi
