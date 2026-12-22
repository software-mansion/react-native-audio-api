#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/effects/WaveShaperNode.h>
#include <audioapi/core/types/EnumParser.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/effects/WaveShaperNodeHostObject.h>
#include <audioapi/jsi/HostObjects/utils/NodeOptionsParser.h>
#include <audioapi/jsi/JsiUtils.h>

#include <memory>
#include <utility>

namespace audioapi {

WaveShaperNodeHostObject::WaveShaperNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const WaveShaperOptions &options)
    : AudioNodeHostObject(
          context,
          std::make_unique<WaveShaperNode>(context->getSampleRate(), options),
          options),
      waveShaperNode_(typedAudioNode<WaveShaperNode>(node_)),
      oversample_(options.oversample) {
  addGetters(JSI_EXPORT_PROPERTY_GETTER(WaveShaperNodeHostObject, oversample));
  addSetters(JSI_EXPORT_PROPERTY_SETTER(WaveShaperNodeHostObject, oversample));
  addFunctions(JSI_EXPORT_FUNCTION(WaveShaperNodeHostObject, setCurve));

  if (options.curve != nullptr) {
    curveMemoryPressure_ = options.curve->getSize() * sizeof(float) * 2;
  }
}

void WaveShaperNodeHostObject::scheduleCurveUpdate(const std::shared_ptr<AudioArray> &curve) {
  auto handle = node_->handle;

  curveMemoryPressure_ = curve != nullptr ? curve->getSize() * sizeof(float) * 2 : 0;

  auto event = [handle, node = waveShaperNode_, curve](BaseAudioContext &context) mutable {
    node->setCurve(curve, *context.getDisposer());
  };
  context_->scheduleAudioEvent(std::move(event));
}

JSI_HOST_FUNCTION_IMPL(WaveShaperNodeHostObject, setCurve) {
  std::shared_ptr<AudioArray> curve = nullptr;

  if (!args[0].isNull() && !args[0].isUndefined()) {
    curve = option_parser::parseCurveSequence(runtime, args[0]);
    if (curve != nullptr) {
      thisValue.asObject(runtime).setExternalMemoryPressure(
          runtime, getMemoryPressure() + curve->getSize() * sizeof(float) * 2);
    }
  }

  scheduleCurveUpdate(curve);
  return jsi::Value::undefined();
}

JSI_PROPERTY_GETTER_IMPL(WaveShaperNodeHostObject, oversample) {
  return jsiutils::toJsiValue(runtime, enum_parser::overSampleTypeToString(oversample_));
}

JSI_PROPERTY_SETTER_IMPL(WaveShaperNodeHostObject, oversample) {
  auto handle = node_->handle;
  auto oversample = enum_parser::overSampleTypeFromString(value.asString(runtime).utf8(runtime));

  // Build all resamplers on the JS thread so the audio thread only does
  // pointer swaps.
  const auto sampleRate = context_->getSampleRate();
  const auto channelCount = waveShaperNode_->getChannelCount();
  auto update = std::make_unique<OversampleUpdate>();
  update->type = oversample;
  update->pairs.reserve(channelCount);
  for (size_t i = 0; i < channelCount; ++i) {
    update->pairs.emplace_back(dsp::WaveShaper::makeResamplers(oversample, sampleRate));
  }

  auto event = [handle, node = waveShaperNode_, update = std::move(update)](
                   BaseAudioContext &context) mutable {
    node->setOversample(std::move(update), *context.getDisposer());
  };
  context_->scheduleAudioEvent(std::move(event));
  oversample_ = oversample;
}

} // namespace audioapi
