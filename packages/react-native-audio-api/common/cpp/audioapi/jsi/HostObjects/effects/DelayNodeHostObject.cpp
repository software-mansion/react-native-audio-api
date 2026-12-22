#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/effects/DelayNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/effects/DelayNodeHostObject.h>
#include <audioapi/jsi/HostObjects/param/AudioParamHostObject.h>

#include <memory>

namespace audioapi {

DelayNodeHostObject::DelayNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const DelayOptions &options)
    : AudioNodeHostObject(
          context,
          std::make_unique<DelayNode>(context->getSampleRate(), options),
          options),
      delayNode_(typedAudioNode<DelayNode>(node_)) {
  delayTimeParam_ =
      std::make_shared<AudioParamHostObject>(context_, node_, delayNode_->getDelayTimeParam());

  addGetters(JSI_EXPORT_PROPERTY_GETTER(DelayNodeHostObject, delayTime));
}

JSI_PROPERTY_GETTER_IMPL(DelayNodeHostObject, delayTime) {
  return jsi::Object::createFromHostObject(runtime, delayTimeParam_);
}

size_t DelayNodeHostObject::getMemoryPressure() const {
  const size_t delayBufferBytes = delayNode_->getDelayBufferSize() * channelCount_ * sizeof(float);
  return AudioNodeHostObject::getMemoryPressure() + kAudioParamBytes + delayBufferBytes;
}

} // namespace audioapi
