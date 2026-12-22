#include <audioapi/jsi/audiodata/AudioBufferHostObject.h>
#include <audioapi/jsi/utils/JsiUtils.h>

#include <audioapi/jsi/audiodata/AudioArrayView.h>

#include <cstddef>
#include <memory>

namespace audioapi {

AudioBufferHostObject::AudioBufferHostObject(const std::shared_ptr<AudioBuffer> &audioBuffer)
    : sharedBuffer_(std::make_shared<SharedAudioBuffer>(audioBuffer)) {
  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferHostObject, sampleRate),
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferHostObject, length),
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferHostObject, duration),
      JSI_EXPORT_PROPERTY_GETTER(AudioBufferHostObject, numberOfChannels));

  addFunctions(
      JSI_EXPORT_FUNCTION(AudioBufferHostObject, getChannelData),
      JSI_EXPORT_FUNCTION(AudioBufferHostObject, copyFromChannel),
      JSI_EXPORT_FUNCTION(AudioBufferHostObject, copyToChannel));
}

jsi::Object AudioBufferHostObject::createJsObject(
    jsi::Runtime &runtime,
    const std::shared_ptr<AudioBuffer> &audioBuffer) {
  auto hostObject = std::make_shared<AudioBufferHostObject>(audioBuffer);
  return jsiutils::createHostObject(runtime, hostObject, hostObject->getSizeInBytes());
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferHostObject, sampleRate) {
  return {sharedBuffer_->getSamples()->getSampleRate()};
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferHostObject, length) {
  return {static_cast<double>(sharedBuffer_->getSamples()->getSize())};
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferHostObject, duration) {
  return {sharedBuffer_->getSamples()->getDuration()};
}

JSI_PROPERTY_GETTER_IMPL(AudioBufferHostObject, numberOfChannels) {
  return {static_cast<int>(sharedBuffer_->getSamples()->getNumberOfChannels())};
}

JSI_HOST_FUNCTION_IMPL(AudioBufferHostObject, getChannelData) {
  auto channel = sharedBuffer_->exposeChannel(static_cast<size_t>(args[0].getNumber()));
  auto arrayBuffer = jsi::ArrayBuffer(runtime, std::make_shared<AudioArrayView>(channel));

  auto float32ArrayCtor = runtime.global().getPropertyAsFunction(runtime, "Float32Array");
  return float32ArrayCtor.callAsConstructor(runtime, arrayBuffer).getObject(runtime);
}

JSI_HOST_FUNCTION_IMPL(AudioBufferHostObject, copyFromChannel) {
  auto destination = jsiutils::typedArrayElements<float>(runtime, args[0]);
  sharedBuffer_->copyFromChannel(
      destination.data(),
      destination.size(),
      static_cast<size_t>(args[1].getNumber()),
      args[2].getNumber());

  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioBufferHostObject, copyToChannel) {
  auto source = jsiutils::typedArrayElements<const float>(runtime, args[0]);
  sharedBuffer_->copyToChannel(
      source.data(), source.size(), static_cast<size_t>(args[1].getNumber()), args[2].getNumber());

  return jsi::Value::undefined();
}

} // namespace audioapi
