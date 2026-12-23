#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/graph/BridgeNode.h>
#include <audioapi/core/param/AudioParam.h>
#include <audioapi/core/param/ParamEvent.h>
#include <audioapi/jsi/core/param/AudioParamHostObject.h>
#include <audioapi/jsi/utils/HostObject.h>
#include <audioapi/jsi/utils/JsiUtils.h>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {

AudioParamHostObject::AudioParamHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    ControlVertex *ownerNode,
    const std::shared_ptr<AudioParam> &param)
    : graph_(context->getGraph()),
      context_(context),
      owner_(ownerNode->handle),
      param_(param),
      defaultValue_(param->getDefaultValue()),
      minValue_(param->getMinValue()),
      maxValue_(param->getMaxValue()) {
  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(AudioParamHostObject, value),
      JSI_EXPORT_PROPERTY_GETTER(AudioParamHostObject, defaultValue),
      JSI_EXPORT_PROPERTY_GETTER(AudioParamHostObject, minValue),
      JSI_EXPORT_PROPERTY_GETTER(AudioParamHostObject, maxValue));

  addFunctions(
      JSI_EXPORT_FUNCTION(AudioParamHostObject, setValueAtTime),
      JSI_EXPORT_FUNCTION(AudioParamHostObject, linearRampToValueAtTime),
      JSI_EXPORT_FUNCTION(AudioParamHostObject, exponentialRampToValueAtTime),
      JSI_EXPORT_FUNCTION(AudioParamHostObject, setTargetAtTime),
      JSI_EXPORT_FUNCTION(AudioParamHostObject, setValueCurveAtTime),
      JSI_EXPORT_FUNCTION(AudioParamHostObject, cancelScheduledValues),
      JSI_EXPORT_FUNCTION(AudioParamHostObject, cancelAndHoldAtTime),
      JSI_EXPORT_FUNCTION(AudioParamHostObject, checkCurveExclusion));

  addSetters(JSI_EXPORT_PROPERTY_SETTER(AudioParamHostObject, value));
}

AudioParamHostObject::~AudioParamHostObject() {
  if (graph_ && bridgeNode_ != nullptr) {
    // Remove the bridge node itself
    (void)graph_->removeNode(bridgeNode_);
    bridgeNode_ = nullptr;
  }
}

JSI_PROPERTY_GETTER_IMPL(AudioParamHostObject, value) {
  return {param_->getValue()};
}

JSI_PROPERTY_GETTER_IMPL(AudioParamHostObject, defaultValue) {
  return {defaultValue_};
}

JSI_PROPERTY_GETTER_IMPL(AudioParamHostObject, minValue) {
  return {minValue_};
}

JSI_PROPERTY_GETTER_IMPL(AudioParamHostObject, maxValue) {
  return {maxValue_};
}

JSI_PROPERTY_SETTER_IMPL(AudioParamHostObject, value) {
  auto event = [param = param_, value = static_cast<float>(value.getNumber())](BaseAudioContext &) {
    param->setValue(value);
  };

  context_->scheduleAudioEvent(std::move(event));
}

JSI_HOST_FUNCTION_IMPL(AudioParamHostObject, setValueAtTime) {
  auto startTime = args[1].getNumber();
  controlQueue_.purge(context_->getCurrentTime());
  controlQueue_.push(ParamEvent(ParamEventType::SET_VALUE, startTime));

  auto event = [param = param_, value = static_cast<float>(args[0].getNumber()), startTime](
                   BaseAudioContext &) {
    param->setValueAtTime(value, startTime);
  };

  context_->scheduleAudioEvent(std::move(event));
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioParamHostObject, linearRampToValueAtTime) {
  auto endTime = args[1].getNumber();
  controlQueue_.purge(context_->getCurrentTime());
  controlQueue_.push(ParamEvent(ParamEventType::LINEAR_RAMP, endTime));

  auto event = [param = param_, value = static_cast<float>(args[0].getNumber()), endTime](
                   BaseAudioContext &) {
    param->linearRampToValueAtTime(value, endTime);
  };

  context_->scheduleAudioEvent(std::move(event));
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioParamHostObject, exponentialRampToValueAtTime) {
  auto endTime = args[1].getNumber();
  controlQueue_.purge(context_->getCurrentTime());
  controlQueue_.push(ParamEvent(ParamEventType::EXPONENTIAL_RAMP, endTime));

  auto event = [param = param_, value = static_cast<float>(args[0].getNumber()), endTime](
                   BaseAudioContext &) {
    param->exponentialRampToValueAtTime(value, endTime);
  };

  context_->scheduleAudioEvent(std::move(event));
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioParamHostObject, setTargetAtTime) {
  auto startTime = args[1].getNumber();
  controlQueue_.purge(context_->getCurrentTime());
  controlQueue_.push(ParamEvent(ParamEventType::SET_TARGET, startTime));

  auto event = [param = param_,
                target = static_cast<float>(args[0].getNumber()),
                startTime,
                timeConstant = args[2].getNumber()](BaseAudioContext &) {
    param->setTargetAtTime(target, startTime, timeConstant);
  };

  context_->scheduleAudioEvent(std::move(event));
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioParamHostObject, setValueCurveAtTime) {
  auto startTime = args[1].getNumber();
  auto duration = args[2].getNumber();
  // Throws on a bad array, so it runs before the event is recorded.
  auto rawValues = jsiutils::typedArrayElements<float>(runtime, args[0]);
  auto length = static_cast<int>(rawValues.size());
  auto values = std::make_shared<AudioArray>(rawValues.data(), length);

  controlQueue_.purge(context_->getCurrentTime());
  controlQueue_.push(ParamEvent(ParamEventType::SET_VALUE_CURVE, startTime, startTime + duration));

  auto event = [param = param_, values, length, startTime, duration](BaseAudioContext &) {
    param->setValueCurveAtTime(values, length, startTime, duration);
  };

  context_->scheduleAudioEvent(std::move(event));
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioParamHostObject, cancelScheduledValues) {
  auto cancelTime = args[0].getNumber();
  controlQueue_.cancelScheduledValues(cancelTime);

  auto event = [param = param_, cancelTime](BaseAudioContext &) {
    param->cancelScheduledValues(cancelTime);
  };

  context_->scheduleAudioEvent(std::move(event));
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioParamHostObject, cancelAndHoldAtTime) {
  auto cancelTime = args[0].getNumber();
  controlQueue_.cancelScheduledValues(cancelTime);

  auto event = [param = param_, cancelTime](BaseAudioContext &) {
    param->cancelAndHoldAtTime(cancelTime);
  };

  context_->scheduleAudioEvent(std::move(event));
  return jsi::Value::undefined();
}

void AudioParamHostObject::connectToGraph() {
  if (isConnectedToGraph_ || graph_ == nullptr) {
    return;
  }

  auto bridgeGraphObject = std::make_unique<graph::BridgeNode>(param_);
  bridgeNode_ = graph_->addNode(std::move(bridgeGraphObject));
  // Connect bridge → owner so topological sort orders correctly. A released owner leaves the bridge
  // without a consumer, so it never renders: its param belongs to a node that is gone.
  if (const auto owner = owner_.lock()) {
    (void)graph_->addEdge(bridgeNode_, graph_->vertexOf(*owner));
  }
  isConnectedToGraph_ = true;
}

JSI_HOST_FUNCTION_IMPL(AudioParamHostObject, checkCurveExclusion) {
  return jsiutils::toJsResult(runtime, checkCurveExclusionFromJSI(runtime, args));
}

Result<NoneType, std::string> AudioParamHostObject::checkCurveExclusionFromJSI(
    jsi::Runtime &runtime,
    const jsi::Value *args) {
  auto arg = args[0].getObject(runtime);
  auto type = static_cast<ParamEventType>(arg.getProperty(runtime, "type").getNumber());
  auto automationTime = arg.getProperty(runtime, "automationTime").getNumber();

  ParamEvent event;
  if (type == ParamEventType::SET_VALUE_CURVE) {
    auto duration = arg.getProperty(runtime, "duration").getNumber();
    event = ParamEvent(type, automationTime, automationTime + duration);
  } else {
    event = ParamEvent(type, automationTime);
  }

  return controlQueue_.checkCurveExclusion(event);
}

} // namespace audioapi
