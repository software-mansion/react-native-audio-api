#include <audioapi/HostObjects/sources/StreamingSourceNodeHostObject.h>

#include <audioapi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/HostObjects/sources/AudioScheduledSourceNodeHostObject.h>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/StreamingSourceNode.h>
#include <audioapi/types/NodeOptions.h>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {

StreamingSourceNodeHostObject::StreamingSourceNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    AudioFileSourceOptions &options)
    : AudioScheduledSourceNodeHostObject(
          context,
          std::make_unique<StreamingSourceNode>(context, options),
          options),
      audioFileSourceNode_(typedAudioNode<StreamingSourceNode>(node_)),
      loop_(options.loop),
      duration_(audioFileSourceNode_->getDuration()),
      volume_(options.volume),
      playbackRate_(options.playbackRate),
      preservesPitch_(options.preservesPitch) {
  if (audioFileSourceNode_->isHlsStreaming()) {
    playbackRate_ = 1.0f;
  }

  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(StreamingSourceNodeHostObject, volume),
      JSI_EXPORT_PROPERTY_GETTER(StreamingSourceNodeHostObject, playbackRate),
      JSI_EXPORT_PROPERTY_GETTER(StreamingSourceNodeHostObject, preservesPitch),
      JSI_EXPORT_PROPERTY_GETTER(StreamingSourceNodeHostObject, loop),
      JSI_EXPORT_PROPERTY_GETTER(StreamingSourceNodeHostObject, currentTime),
      JSI_EXPORT_PROPERTY_GETTER(StreamingSourceNodeHostObject, duration));
  addSetters(
      JSI_EXPORT_PROPERTY_SETTER(StreamingSourceNodeHostObject, onpositionchanged),
      JSI_EXPORT_PROPERTY_SETTER(StreamingSourceNodeHostObject, onbufferingstatechanged),
      JSI_EXPORT_PROPERTY_SETTER(StreamingSourceNodeHostObject, volume),
      JSI_EXPORT_PROPERTY_SETTER(StreamingSourceNodeHostObject, playbackRate),
      JSI_EXPORT_PROPERTY_SETTER(StreamingSourceNodeHostObject, preservesPitch),
      JSI_EXPORT_PROPERTY_SETTER(StreamingSourceNodeHostObject, loop));

  addFunctions(
      JSI_EXPORT_FUNCTION(StreamingSourceNodeHostObject, pause),
      JSI_EXPORT_FUNCTION(StreamingSourceNodeHostObject, start),
      JSI_EXPORT_FUNCTION(StreamingSourceNodeHostObject, seekToTime));
}

StreamingSourceNodeHostObject::~StreamingSourceNodeHostObject() {
  audioFileSourceNode_->assignOnPositionChangedCallbackId(0);
  audioFileSourceNode_->assignOnBufferingStateChangeCallbackId(0);
}

JSI_PROPERTY_GETTER_IMPL(StreamingSourceNodeHostObject, volume) {
  return {volume_};
}

JSI_PROPERTY_SETTER_IMPL(StreamingSourceNodeHostObject, volume) {
  volume_ = static_cast<float>(value.getNumber());
  auto event = [node = audioFileSourceNode_, volume = volume_](BaseAudioContext &) {
    node->setVolume(volume);
  };
  context_->scheduleAudioEvent(std::move(event));
}

JSI_PROPERTY_GETTER_IMPL(StreamingSourceNodeHostObject, playbackRate) {
  return {playbackRate_};
}

JSI_PROPERTY_SETTER_IMPL(StreamingSourceNodeHostObject, playbackRate) {
  if (audioFileSourceNode_->isHlsStreaming()) {
    return;
  }

  playbackRate_ = static_cast<float>(value.getNumber());
  auto event = [node = audioFileSourceNode_,
                playbackRate = this->playbackRate_](BaseAudioContext &) {
    node->setPlaybackRate(playbackRate);
  };
  context_->scheduleAudioEvent(std::move(event));
}

JSI_PROPERTY_GETTER_IMPL(StreamingSourceNodeHostObject, preservesPitch) {
  return {preservesPitch_};
}

JSI_PROPERTY_SETTER_IMPL(StreamingSourceNodeHostObject, preservesPitch) {
  preservesPitch_ = value.getBool();
  auto event = [node = audioFileSourceNode_,
                preservesPitch = this->preservesPitch_](BaseAudioContext &) {
    node->setPreservesPitch(preservesPitch);
  };
  context_->scheduleAudioEvent(std::move(event));
}

JSI_PROPERTY_GETTER_IMPL(StreamingSourceNodeHostObject, loop) {
  return {loop_};
}

JSI_PROPERTY_SETTER_IMPL(StreamingSourceNodeHostObject, loop) {
  loop_ = value.getBool();
  auto event = [node = audioFileSourceNode_, loop = loop_](BaseAudioContext &) {
    node->setLoop(loop);
  };
  context_->scheduleAudioEvent(std::move(event));
}

JSI_PROPERTY_GETTER_IMPL(StreamingSourceNodeHostObject, currentTime) {
  return {audioFileSourceNode_->getCurrentTime()};
}

JSI_PROPERTY_GETTER_IMPL(StreamingSourceNodeHostObject, duration) {
  return {duration_};
}

JSI_HOST_FUNCTION_IMPL(StreamingSourceNodeHostObject, pause) {
  auto event = [node = audioFileSourceNode_](BaseAudioContext &) {
    node->pause();
  };
  context_->scheduleAudioEvent(std::move(event));
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(StreamingSourceNodeHostObject, seekToTime) {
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

JSI_PROPERTY_SETTER_IMPL(StreamingSourceNodeHostObject, onpositionchanged) {
  audioFileSourceNode_->assignOnPositionChangedCallbackId(
      std::stoull(value.getString(runtime).utf8(runtime)));
}

JSI_PROPERTY_SETTER_IMPL(StreamingSourceNodeHostObject, onbufferingstatechanged) {
  audioFileSourceNode_->assignOnBufferingStateChangeCallbackId(
      std::stoull(value.getString(runtime).utf8(runtime)));
}

} // namespace audioapi
