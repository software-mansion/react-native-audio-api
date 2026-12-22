#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/ConstantSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/param/AudioParamHostObject.h>
#include <audioapi/jsi/HostObjects/sources/ConstantSourceNodeHostObject.h>
#include <memory>

namespace audioapi {

ConstantSourceNodeHostObject::ConstantSourceNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const ConstantSourceOptions &options)
    : AudioScheduledSourceNodeHostObject(
          context,
          std::make_unique<ConstantSourceNode>(context, options),
          options),
      constantSourceNode_(typedAudioNode<ConstantSourceNode>(node_)) {
  offsetParam_ = std::make_shared<AudioParamHostObject>(
      context_, node_, constantSourceNode_->getOffsetParam());

  addGetters(JSI_EXPORT_PROPERTY_GETTER(ConstantSourceNodeHostObject, offset));
}

JSI_PROPERTY_GETTER_IMPL(ConstantSourceNodeHostObject, offset) {
  return jsi::Object::createFromHostObject(runtime, offsetParam_);
}
} // namespace audioapi
