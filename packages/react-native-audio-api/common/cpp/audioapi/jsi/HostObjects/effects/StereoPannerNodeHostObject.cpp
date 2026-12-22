#include <audioapi/jsi/HostObjects/effects/StereoPannerNodeHostObject.h>

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/effects/StereoPannerNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/param/AudioParamHostObject.h>
#include <memory>

namespace audioapi {

StereoPannerNodeHostObject::StereoPannerNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const StereoPannerOptions &options)
    : AudioNodeHostObject(
          context,
          std::make_unique<StereoPannerNode>(context->getSampleRate(), options),
          options),
      stereoPannerNode_(typedAudioNode<StereoPannerNode>(node_)) {
  panParam_ =
      std::make_shared<AudioParamHostObject>(context_, node_, stereoPannerNode_->getPanParam());

  addGetters(JSI_EXPORT_PROPERTY_GETTER(StereoPannerNodeHostObject, pan));
}

JSI_PROPERTY_GETTER_IMPL(StereoPannerNodeHostObject, pan) {
  return jsi::Object::createFromHostObject(runtime, panParam_);
}

} // namespace audioapi
