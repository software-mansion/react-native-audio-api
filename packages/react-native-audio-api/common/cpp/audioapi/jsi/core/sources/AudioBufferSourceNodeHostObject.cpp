#include <audioapi/jsi/core/sources/AudioBufferSourceNodeHostObject.h>

#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/AudioBufferSourceNode.h>
#include <audioapi/core/sources/SharedAudioBuffer.h>
#include <audioapi/core/types/NodeOptions.h>
#include <audioapi/jsi/audiodata/AudioBufferHostObject.h>
#include <audioapi/jsi/core/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/core/param/AudioParamHostObject.h>

#include <memory>
#include <string>
#include <utility>

namespace audioapi {

AudioBufferSourceNodeHostObject::AudioBufferSourceNodeHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    const AudioBufferSourceOptions &options)
    : AudioScheduledSourceNodeHostObject(
          context,
          std::make_unique<AudioBufferSourceNode>(context, options),
          options),
      audioBufferSourceNode_(typedAudioNode<AudioBufferSourceNode>(node_)),
      detuneParam_(
          std::make_shared<AudioParamHostObject>(
              context_,
              node_,
              audioBufferSourceNode_->getDetuneParam())),
      playbackRateParam_(
          std::make_shared<AudioParamHostObject>(
              context_,
              node_,
              audioBufferSourceNode_->getPlaybackRateParam())),
      onpositionchangedInterval_(options.onpositionchangedInterval),
      pitchCorrection_(options.pitchCorrection),
      loop_(options.loop),
      loopStart_(options.loopStart),
      loopEnd_(options.loopEnd) {
  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferSourceNodeHostObject, detune),
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferSourceNodeHostObject, playbackRate),
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferSourceNodeHostObject, onpositionchangedInterval),
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferSourceNodeHostObject, loop),
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferSourceNodeHostObject, loopStart),
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferSourceNodeHostObject, loopEnd));

  addSetters(
      JSI_EXPORT_PROPERTY_SETTER(AudioBufferSourceNodeHostObject, onpositionchanged),
      JSI_EXPORT_PROPERTY_SETTER(AudioBufferSourceNodeHostObject, onpositionchangedInterval),
      JSI_EXPORT_PROPERTY_SETTER(AudioBufferSourceNodeHostObject, loop),
      JSI_EXPORT_PROPERTY_SETTER(AudioBufferSourceNodeHostObject, loopStart),
      JSI_EXPORT_PROPERTY_SETTER(AudioBufferSourceNodeHostObject, loopEnd),
      JSI_EXPORT_PROPERTY_SETTER(AudioBufferSourceNodeHostObject, onloopended));

  // start method is overridden in this class
  functions_->erase("start");

  addFunctions(
      JSI_EXPORT_FUNCTION(AudioBufferSourceNodeHostObject, start),
      JSI_EXPORT_FUNCTION(AudioBufferSourceNodeHostObject, setBuffer));
}

AudioBufferSourceNodeHostObject::~AudioBufferSourceNodeHostObject() {
  // When JSI object is garbage collected (together with the eventual callback),
  // underlying source node might still be active and try to call the
  // non-existing callback.
  audioBufferSourceNode_->assignOnLoopEndedCallbackId(0);
  audioBufferSourceNode_->assignOnPositionChangedCallbackId(0);
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferSourceNodeHostObject, detune) {
  return jsi::Object::createFromHostObject(runtime, detuneParam_);
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferSourceNodeHostObject, playbackRate) {
  return jsi::Object::createFromHostObject(runtime, playbackRateParam_);
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferSourceNodeHostObject, onpositionchangedInterval) {
  return {onpositionchangedInterval_};
}

JSI_PROPERTY_SETTER_IMPL(AudioBufferSourceNodeHostObject, onpositionchanged) {
  audioBufferSourceNode_->assignOnPositionChangedCallbackId(
      std::stoull(value.getString(runtime).utf8(runtime)));
}

JSI_PROPERTY_SETTER_IMPL(AudioBufferSourceNodeHostObject, onpositionchangedInterval) {
  auto handle = node_->handle;
  auto interval = static_cast<int>(value.getNumber());

  auto event = [handle, node = audioBufferSourceNode_, interval](BaseAudioContext &) {
    node->setOnPositionChangedInterval(interval);
  };

  context_->scheduleAudioEvent(std::move(event));
  onpositionchangedInterval_ = interval;
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferSourceNodeHostObject, loop) {
  return {loop_};
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferSourceNodeHostObject, loopStart) {
  return {loopStart_};
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferSourceNodeHostObject, loopEnd) {
  return {loopEnd_};
}

JSI_PROPERTY_SETTER_IMPL(AudioBufferSourceNodeHostObject, loop) {
  auto handle = node_->handle;
  auto loop = value.getBool();

  auto event = [handle, node = audioBufferSourceNode_, loop](BaseAudioContext &) {
    node->setLoop(loop);
  };

  context_->scheduleAudioEvent(std::move(event));
  loop_ = loop;
}

JSI_PROPERTY_SETTER_IMPL(AudioBufferSourceNodeHostObject, loopStart) {
  auto handle = node_->handle;
  auto loopStart = value.getNumber();

  auto event = [handle, node = audioBufferSourceNode_, loopStart](BaseAudioContext &) {
    node->setLoopStart(loopStart);
  };

  context_->scheduleAudioEvent(std::move(event));
  loopStart_ = loopStart;
}

JSI_PROPERTY_SETTER_IMPL(AudioBufferSourceNodeHostObject, loopEnd) {
  auto handle = node_->handle;
  auto loopEnd = value.getNumber();

  auto event = [handle, node = audioBufferSourceNode_, loopEnd](BaseAudioContext &) {
    node->setLoopEnd(loopEnd);
  };

  context_->scheduleAudioEvent(std::move(event));
  loopEnd_ = loopEnd;
}

JSI_PROPERTY_SETTER_IMPL(AudioBufferSourceNodeHostObject, onloopended) {
  audioBufferSourceNode_->assignOnLoopEndedCallbackId(
      std::stoull(value.getString(runtime).utf8(runtime)));
}

JSI_HOST_FUNCTION_IMPL(AudioBufferSourceNodeHostObject, start) {
  hasBeenStarted_ = true;
  acquireBufferContent();

  auto handle = node_->handle;
  auto event = [handle,
                node = audioBufferSourceNode_,
                when = args[0].getNumber(),
                offset = args[1].getNumber(),
                duration = args[2].isUndefined() ? -1 : args[2].getNumber()](BaseAudioContext &) {
    node->start(when, offset, duration);
  };
  context_->scheduleAudioEvent(std::move(event));

  return jsi::Value::undefined();
}

void AudioBufferSourceNodeHostObject::acquireBufferContent() {
  auto buffers =
      prepareNodeBuffers(assignedBuffer_ == nullptr ? nullptr : assignedBuffer_->acquireContent());
  auto event =
      [handle = node_->handle, node = audioBufferSourceNode_, buffers](BaseAudioContext &context) {
        node->setBuffer(buffers.nodeBuffer, buffers.audioBuffer, *context.getDisposer());
      };
  context_->scheduleAudioEvent(std::move(event));
}

JSI_HOST_FUNCTION_IMPL(AudioBufferSourceNodeHostObject, setBuffer) {
  if (args[0].isNull()) {
    setBuffer(nullptr);
  } else {
    setBuffer(
        args[0].getObject(runtime).asHostObject<AudioBufferHostObject>(runtime)->sharedBuffer_);
  }

  return jsi::Value::undefined();
}

AudioBufferSourceNodeHostObject::NodeBuffers AudioBufferSourceNodeHostObject::prepareNodeBuffers(
    const std::shared_ptr<AudioBuffer> &acquiredContent) {
  NodeBuffers buffers;

  if (acquiredContent == nullptr) {
    buffers.nodeBuffer = nullptr;
    buffers.audioBuffer = std::make_shared<DSPAudioBuffer>(
        RENDER_QUANTUM_SIZE,
        AudioBufferSourceOptions::kDefaultOutputChannelNumber,
        context_->getSampleRate());
    return buffers;
  }

  if (pitchCorrection_ && !pitchCorrectionEnabled_) {
    audioBufferSourceNode_->enablePitchCorrection(acquiredContent->getNumberOfChannels());
    pitchCorrectionEnabled_ = true;
  }

  buffers.nodeBuffer = acquiredContent;

  buffers.audioBuffer = std::make_shared<DSPAudioBuffer>(
      RENDER_QUANTUM_SIZE, buffers.nodeBuffer->getNumberOfChannels(), context_->getSampleRate());
  return buffers;
}

void AudioBufferSourceNodeHostObject::setBuffer(const std::shared_ptr<SharedAudioBuffer> &buffer) {
  assignedBuffer_ = buffer;

  // Publish the new output width on the control thread before renegotiation so
  // MAX / CLAMPED_MAX downstream nodes see it immediately
  const size_t newOutputChannelNumber = buffer == nullptr
      ? AudioBufferSourceOptions::kDefaultOutputChannelNumber
      : buffer->getSamples()->getNumberOfChannels();
  if (newOutputChannelNumber != audioBufferSourceNode_->getOutputChannelNumber()) {
    audioBufferSourceNode_->setOutputChannelNumber(newOutputChannelNumber);
    (void)renegotiate();
  }

  // Per Web Audio, assigning a buffer to an already-started source acquires its
  // content right away, because start() had nothing to acquire back then.
  if (hasBeenStarted_) {
    acquireBufferContent();
  }
}

} // namespace audioapi
