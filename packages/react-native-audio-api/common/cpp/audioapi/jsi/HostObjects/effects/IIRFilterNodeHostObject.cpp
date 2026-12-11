#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/effects/IIRFilterNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/effects/IIRFilterNodeHostObject.h>
#include <audioapi/jsi/JsiUtils.h>
#include <algorithm>
#include <memory>

namespace audioapi {

IIRFilterNodeHostObject::IIRFilterNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const IIRFilterOptions &options)
    : AudioNodeHostObject(
          context,
          std::make_unique<IIRFilterNode>(context->getSampleRate(), options),
          options),
      iirFilterNode_(typedAudioNode<IIRFilterNode>(node_)) {

  addFunctions(JSI_EXPORT_FUNCTION(IIRFilterNodeHostObject, getFrequencyResponse));
}

JSI_HOST_FUNCTION_IMPL(IIRFilterNodeHostObject, getFrequencyResponse) {
  auto frequencies = jsiutils::typedArrayElements<float>(runtime, args[0]);
  auto magResponseOut = jsiutils::typedArrayElements<float>(runtime, args[1]);
  auto phaseResponseOut = jsiutils::typedArrayElements<float>(runtime, args[2]);

  iirFilterNode_->getFrequencyResponse(
      frequencies.data(),
      magResponseOut.data(),
      phaseResponseOut.data(),
      std::min({frequencies.size(), magResponseOut.size(), phaseResponseOut.size()}));

  return jsi::Value::undefined();
}

} // namespace audioapi
