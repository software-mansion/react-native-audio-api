#include <audioapi/HostObjects/sources/StreamSourceNodeHostObject.h>

#include <audioapi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/HostObjects/sources/AudioScheduledSourceNodeHostObject.h>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/StreamSourceNode.h>
#include <audioapi/types/NodeOptions.h>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {

StreamSourceNodeHostObject::StreamSourceNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    AudioFileSourceOptions &options)
    : AudioScheduledSourceNodeHostObject(
          context,
          std::make_unique<StreamSourceNode>(context, options),
          options),
      audioFileSourceNode_(typedAudioNode<StreamSourceNode>(node_)),
      loop_(options.loop),
      duration_(audioFileSourceNode_->getDuration()),
      volume_(options.volume),
      playbackRate_(options.playbackRate),
      preservesPitch_(options.preservesPitch) {
  if (audioFileSourceNode_->isLive()) {
    playbackRate_ = 1.0f;
  }

  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(StreamSourceNodeHostObject, volume),
      JSI_EXPORT_PROPERTY_GETTER(StreamSourceNodeHostObject, playbackRate),
      JSI_EXPORT_PROPERTY_GETTER(StreamSourceNodeHostObject, preservesPitch),
      JSI_EXPORT_PROPERTY_GETTER(StreamSourceNodeHostObject, loop),
      JSI_EXPORT_PROPERTY_GETTER(StreamSourceNodeHostObject, currentTime),
      JSI_EXPORT_PROPERTY_GETTER(StreamSourceNodeHostObject, duration));
  addSetters(
      JSI_EXPORT_PROPERTY_SETTER(StreamSourceNodeHostObject, onpositionchanged),
      JSI_EXPORT_PROPERTY_SETTER(StreamSourceNodeHostObject, onbufferingstatechanged),
      JSI_EXPORT_PROPERTY_SETTER(StreamSourceNodeHostObject, volume),
      JSI_EXPORT_PROPERTY_SETTER(StreamSourceNodeHostObject, playbackRate),
      JSI_EXPORT_PROPERTY_SETTER(StreamSourceNodeHostObject, preservesPitch),
      JSI_EXPORT_PROPERTY_SETTER(StreamSourceNodeHostObject, loop));

  addFunctions(
      JSI_EXPORT_FUNCTION(StreamSourceNodeHostObject, pause),
      JSI_EXPORT_FUNCTION(StreamSourceNodeHostObject, start),
      JSI_EXPORT_FUNCTION(StreamSourceNodeHostObject, seekToTime));
}

StreamSourceNodeHostObject::~StreamSourceNodeHostObject() {
  audioFileSourceNode_->assignOnPositionChangedCallbackId(0);
  audioFileSourceNode_->assignOnBufferingStateChangeCallbackId(0);
}

JSI_PROPERTY_GETTER_IMPL(StreamSourceNodeHostObject, volume) {
  return {volume_};
}

JSI_PROPERTY_SETTER_IMPL(StreamSourceNodeHostObject, volume) {
  volume_ = static_cast<float>(value.getNumber());
  auto event = [node = audioFileSourceNode_, volume = volume_](BaseAudioContext &) {
    node->setVolume(volume);
  };
  context_->scheduleAudioEvent(std::move(event));
}

JSI_PROPERTY_GETTER_IMPL(StreamSourceNodeHostObject, playbackRate) {
  return {playbackRate_};
}

JSI_PROPERTY_SETTER_IMPL(StreamSourceNodeHostObject, playbackRate) {
  if (audioFileSourceNode_->isLive()) {
    return;
  }

  playbackRate_ = static_cast<float>(value.getNumber());
  auto event = [node = audioFileSourceNode_,
                playbackRate = this->playbackRate_](BaseAudioContext &) {
    node->setPlaybackRate(playbackRate);
  };
  context_->scheduleAudioEvent(std::move(event));
}

JSI_PROPERTY_GETTER_IMPL(StreamSourceNodeHostObject, preservesPitch) {
  return {preservesPitch_};
}

JSI_PROPERTY_SETTER_IMPL(StreamSourceNodeHostObject, preservesPitch) {
  preservesPitch_ = value.getBool();
  auto event = [node = audioFileSourceNode_,
                preservesPitch = this->preservesPitch_](BaseAudioContext &) {
    node->setPreservesPitch(preservesPitch);
  };
  context_->scheduleAudioEvent(std::move(event));
}

JSI_PROPERTY_GETTER_IMPL(StreamSourceNodeHostObject, loop) {
  return {loop_};
}

JSI_PROPERTY_SETTER_IMPL(StreamSourceNodeHostObject, loop) {
  loop_ = value.getBool();
  auto event = [node = audioFileSourceNode_, loop = loop_](BaseAudioContext &) {
    node->setLoop(loop);
  };
  context_->scheduleAudioEvent(std::move(event));
}

JSI_PROPERTY_GETTER_IMPL(StreamSourceNodeHostObject, currentTime) {
  return {audioFileSourceNode_->getCurrentTime()};
}

JSI_PROPERTY_GETTER_IMPL(StreamSourceNodeHostObject, duration) {
  return {duration_};
}

JSI_HOST_FUNCTION_IMPL(StreamSourceNodeHostObject, pause) {
  auto event = [node = audioFileSourceNode_](BaseAudioContext &) {
    node->pause();
  };
  context_->scheduleAudioEvent(std::move(event));
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(StreamSourceNodeHostObject, seekToTime) {
  if (count < 1 || !args[0].isNumber()) {
    return jsi::Value::undefined();
  }
  const double t = args[0].getNumber();

  auto event = [node = audioFileSourceNode_, t](BaseAudioContext &) {
    node->seekToTime(t);
  };
  context_->scheduleAudioEvent(std::move(event));

  return jsi::Value::undefined();
}

JSI_PROPERTY_SETTER_IMPL(StreamSourceNodeHostObject, onpositionchanged) {
  audioFileSourceNode_->assignOnPositionChangedCallbackId(
      std::stoull(value.getString(runtime).utf8(runtime)));
}

JSI_PROPERTY_SETTER_IMPL(StreamSourceNodeHostObject, onbufferingstatechanged) {
  audioFileSourceNode_->assignOnBufferingStateChangeCallbackId(
      std::stoull(value.getString(runtime).utf8(runtime)));
}

} // namespace audioapi
