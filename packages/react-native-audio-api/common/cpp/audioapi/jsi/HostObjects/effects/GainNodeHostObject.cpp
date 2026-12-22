#include <audioapi/jsi/HostObjects/effects/GainNodeHostObject.h>

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/effects/GainNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/param/AudioParamHostObject.h>
#include <memory>

namespace audioapi {

GainNodeHostObject::GainNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const GainOptions &options)
    : AudioNodeHostObject(
          context,
          std::make_unique<GainNode>(context->getSampleRate(), options),
          options),
      gainNode_(typedAudioNode<GainNode>(node_)) {
  gainParam_ = std::make_shared<AudioParamHostObject>(context_, node_, gainNode_->getGainParam());

  addGetters(JSI_EXPORT_PROPERTY_GETTER(GainNodeHostObject, gain));
}

JSI_PROPERTY_GETTER_IMPL(GainNodeHostObject, gain) {
  return jsi::Object::createFromHostObject(runtime, gainParam_);
}

} // namespace audioapi
