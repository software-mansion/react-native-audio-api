#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/sources/AudioScheduledSourceNodeHostObject.h>

#include <memory>
#include <utility>

namespace audioapi {

AudioScheduledSourceNodeHostObject::AudioScheduledSourceNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    std::unique_ptr<AudioNode> node,
    const AudioScheduledSourceNodeOptions &options)
    : AudioNodeHostObject(context, std::move(node), options),
      scheduledSourceNode_(typedAudioNode<AudioScheduledSourceNode>(node_)) {
  addGetters(JSI_EXPORT_PROPERTY_GETTER(AudioScheduledSourceNodeHostObject, hasEnded));
  addSetters(JSI_EXPORT_PROPERTY_SETTER(AudioScheduledSourceNodeHostObject, onended));

  addFunctions(
      JSI_EXPORT_FUNCTION(AudioScheduledSourceNodeHostObject, start),
      JSI_EXPORT_FUNCTION(AudioScheduledSourceNodeHostObject, stop));
}

AudioScheduledSourceNodeHostObject::~AudioScheduledSourceNodeHostObject() {
  // When JSI object is garbage collected (together with the eventual callback),
  // underlying source node might still be active and try to call the
  // non-existing callback.
  scheduledSourceNode_->assignOnEndedCallbackId(0);
}

JSI_PROPERTY_GETTER_IMPL(AudioScheduledSourceNodeHostObject, hasEnded) {
  return {scheduledSourceNode_->hasEnded()};
}

JSI_PROPERTY_SETTER_IMPL(AudioScheduledSourceNodeHostObject, onended) {
  scheduledSourceNode_->assignOnEndedCallbackId(
      std::stoull(value.getString(runtime).utf8(runtime)));
}

JSI_HOST_FUNCTION_IMPL(AudioScheduledSourceNodeHostObject, start) {
  auto handle = node_->handle;
  auto event =
      [handle, node = scheduledSourceNode_, when = args[0].getNumber()](BaseAudioContext &) {
        node->start(when);
      };
  context_->scheduleAudioEvent(std::move(event));

  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioScheduledSourceNodeHostObject, stop) {
  auto handle = node_->handle;
  auto event =
      [handle, node = scheduledSourceNode_, when = args[0].getNumber()](BaseAudioContext &) {
        node->stop(when);
      };
  context_->scheduleAudioEvent(std::move(event));

  return jsi::Value::undefined();
}

} // namespace audioapi
