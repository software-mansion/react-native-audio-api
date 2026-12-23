#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/types/EnumParser.h>
#include <audioapi/decoding/AudioDecoding.h>
#include <audioapi/jsi/audiodata/AudioBufferHostObject.h>
#include <audioapi/jsi/core/AudioListenerHostObject.h>
#include <audioapi/jsi/core/BaseAudioContextHostObject.h>
#include <audioapi/jsi/core/analysis/AnalyserNodeHostObject.h>
#include <audioapi/jsi/core/destinations/AudioDestinationNodeHostObject.h>
#include <audioapi/jsi/core/effects/BiquadFilterNodeHostObject.h>
#include <audioapi/jsi/core/effects/ConvolverNodeHostObject.h>
#include <audioapi/jsi/core/effects/DelayNodeHostObject.h>
#include <audioapi/jsi/core/effects/GainNodeHostObject.h>
#include <audioapi/jsi/core/effects/IIRFilterNodeHostObject.h>
#include <audioapi/jsi/core/effects/PannerNodeHostObject.h>
#include <audioapi/jsi/core/effects/PeriodicWaveHostObject.h>
#include <audioapi/jsi/core/effects/StereoPannerNodeHostObject.h>
#include <audioapi/jsi/core/effects/WaveShaperNodeHostObject.h>
#include <audioapi/jsi/core/effects/channel_merger/ChannelMergerNodeHostObject.h>
#include <audioapi/jsi/core/effects/channel_splitter/ChannelSplitterNodeHostObject.h>
#include <audioapi/jsi/core/sources/AudioBufferQueueSourceNodeHostObject.h>
#include <audioapi/jsi/core/sources/AudioBufferSourceNodeHostObject.h>
#include <audioapi/jsi/core/sources/ConstantSourceNodeHostObject.h>
#include <audioapi/jsi/core/sources/OscillatorNodeHostObject.h>
#include <audioapi/jsi/core/sources/RecorderAdapterNodeHostObject.h>
#include <audioapi/jsi/core/sources/StreamSourceNodeHostObject.h>
#include <audioapi/jsi/core/types/NodeOptionsParser.h>
#include <audioapi/jsi/utils/JsiUtils.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/concurrency/SerialTaskExecutor.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace audioapi {

BaseAudioContextHostObject::BaseAudioContextHostObject(
    const std::shared_ptr<BaseAudioContext> &context,
    jsi::Runtime *runtime,
    const std::shared_ptr<JsEventLoop> &eventLoop,
    int destinationChannelCount)
    : context_(context),
      promiseVendor_(
          std::make_shared<PromiseVendor>(
              runtime,
              eventLoop,
              std::make_shared<SerialTaskExecutor>())) {
  destination_ = std::make_shared<AudioDestinationNodeHostObject>(
      context_, AudioDestinationOptions(destinationChannelCount));
  listener_ = std::make_shared<AudioListenerHostObject>(context_);

  addGetters(
      JSI_EXPORT_PROPERTY_GETTER(BaseAudioContextHostObject, destination),
      JSI_EXPORT_PROPERTY_GETTER(BaseAudioContextHostObject, listener),
      JSI_EXPORT_PROPERTY_GETTER(BaseAudioContextHostObject, sampleRate),
      JSI_EXPORT_PROPERTY_GETTER(BaseAudioContextHostObject, currentTime),
      JSI_EXPORT_PROPERTY_GETTER(BaseAudioContextHostObject, state));

  addSetters(JSI_EXPORT_PROPERTY_SETTER(BaseAudioContextHostObject, onstatechange));

  addFunctions(
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createRecorderAdapter),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createOscillator),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createConstantSource),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createGain),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createDelay),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createStereoPanner),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createPanner),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createBiquadFilter),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createIIRFilter),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createBufferSource),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createStreamSource),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createBufferQueueSource),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createPeriodicWave),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createConvolver),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createAnalyser),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createWaveShaper),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createChannelMerger),
      JSI_EXPORT_FUNCTION(BaseAudioContextHostObject, createChannelSplitter));
}

void BaseAudioContextHostObject::settle(
    const JsPromiseSettler &settler,
    const Result<NoneType, std::string> &result) {
  if (result.is_ok()) {
    settler.resolve([](jsi::Runtime &) { return jsi::Value::undefined(); });
  } else {
    settler.reject(result.unwrap_err());
  }
}

// Explicitly define destructors here, as they to exist in order to act as a
// "key function" for the audio classes - this allow for RTTI to work
// properly across dynamic library boundaries (i.e. dynamic_cast that is used by
// isHostObject method), android specific issue
BaseAudioContextHostObject::~BaseAudioContextHostObject() {
  // The C++ context can outlive this HostObject (lifecycle promises hold it);
  // never let it fire statechange into a GC'd JSI function.
  context_->assignOnStateChangeCallbackId(0);
}

JSI_PROPERTY_GETTER_IMPL(BaseAudioContextHostObject, state) {
  return jsiutils::toJsiValue(runtime, enum_parser::contextStateToString(context_->getState()));
}

JSI_PROPERTY_SETTER_IMPL(BaseAudioContextHostObject, onstatechange) {
  context_->assignOnStateChangeCallbackId(std::stoull(value.getString(runtime).utf8(runtime)));
}

JSI_PROPERTY_GETTER_IMPL(BaseAudioContextHostObject, destination) {
  return jsi::Object::createFromHostObject(runtime, destination_);
}

JSI_PROPERTY_GETTER_IMPL(BaseAudioContextHostObject, listener) {
  return jsi::Object::createFromHostObject(runtime, listener_);
}

JSI_PROPERTY_GETTER_IMPL(BaseAudioContextHostObject, sampleRate) {
  return {context_->getSampleRate()};
}

JSI_PROPERTY_GETTER_IMPL(BaseAudioContextHostObject, currentTime) {
  return {context_->getCurrentTime()};
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createRecorderAdapter) {
  auto recorderAdapterHostObject = std::make_shared<RecorderAdapterNodeHostObject>(context_);
  return jsiutils::createHostObject(
      runtime, recorderAdapterHostObject, recorderAdapterHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createOscillator) {
  const auto options = args[0].asObject(runtime);
  const auto oscillatorOptions = audioapi::option_parser::parseOscillatorOptions(runtime, options);
  auto oscillatorHostObject =
      std::make_shared<OscillatorNodeHostObject>(context_, oscillatorOptions);
  return jsiutils::createHostObject(
      runtime, oscillatorHostObject, oscillatorHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createConstantSource) {
  const auto options = args[0].asObject(runtime);
  const auto constantSourceOptions =
      audioapi::option_parser::parseConstantSourceOptions(runtime, options);
  auto constantSourceHostObject =
      std::make_shared<ConstantSourceNodeHostObject>(context_, constantSourceOptions);
  return jsiutils::createHostObject(
      runtime, constantSourceHostObject, constantSourceHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createGain) {
  const auto options = args[0].asObject(runtime);
  const auto gainOptions = audioapi::option_parser::parseGainOptions(runtime, options);
  auto gainHostObject = std::make_shared<GainNodeHostObject>(context_, gainOptions);
  return jsiutils::createHostObject(runtime, gainHostObject, gainHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createDelay) {
  const auto options = args[0].asObject(runtime);
  const auto delayOptions = audioapi::option_parser::parseDelayOptions(runtime, options);
  auto delayNodeHostObject = std::make_shared<DelayNodeHostObject>(context_, delayOptions);
  return jsiutils::createHostObject(
      runtime, delayNodeHostObject, delayNodeHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createChannelMerger) {
  const auto options = args[0].asObject(runtime);
  const auto mergerOptions = audioapi::option_parser::parseChannelMergerOptions(runtime, options);
  if (mergerOptions.numberOfInputs < 1 || mergerOptions.numberOfInputs > MAX_CHANNEL_COUNT) {
    jsiutils::throwException(
        runtime,
        "IndexSizeError",
        "numberOfInputs for ChannelMergerNode must be in the range [1, 32]");
  }
  auto mergerHostObject = std::make_shared<ChannelMergerNodeHostObject>(context_, mergerOptions);
  return jsiutils::createHostObject(
      runtime, mergerHostObject, mergerHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createChannelSplitter) {
  const auto options = args[0].asObject(runtime);
  const auto splitterOptions =
      audioapi::option_parser::parseChannelSplitterOptions(runtime, options);
  if (splitterOptions.numberOfOutputs < 1 || splitterOptions.numberOfOutputs > MAX_CHANNEL_COUNT) {
    jsiutils::throwException(
        runtime,
        "IndexSizeError",
        "numberOfOutputs for ChannelSplitterNode must be in the range [1, 32]");
  }
  auto splitterHostObject =
      std::make_shared<ChannelSplitterNodeHostObject>(context_, splitterOptions);
  return jsiutils::createHostObject(
      runtime, splitterHostObject, splitterHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createStereoPanner) {
  const auto options = args[0].asObject(runtime);
  const auto stereoPannerOptions =
      audioapi::option_parser::parseStereoPannerOptions(runtime, options);
  auto stereoPannerHostObject =
      std::make_shared<StereoPannerNodeHostObject>(context_, stereoPannerOptions);
  return jsiutils::createHostObject(
      runtime, stereoPannerHostObject, stereoPannerHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createPanner) {
  const auto options = args[0].asObject(runtime);
  const auto pannerOptions = audioapi::option_parser::parsePannerOptions(runtime, options);
  auto pannerHostObject =
      std::make_shared<PannerNodeHostObject>(context_, listener_, pannerOptions);
  return jsiutils::createHostObject(
      runtime, pannerHostObject, pannerHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createBiquadFilter) {
  const auto options = args[0].asObject(runtime);
  const auto biquadFilterOptions =
      audioapi::option_parser::parseBiquadFilterOptions(runtime, options);
  auto biquadFilterHostObject =
      std::make_shared<BiquadFilterNodeHostObject>(context_, biquadFilterOptions);
  return jsiutils::createHostObject(
      runtime, biquadFilterHostObject, biquadFilterHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createIIRFilter) {
  const auto options = args[0].asObject(runtime);
  const auto iirFilterOptions = audioapi::option_parser::parseIIRFilterOptions(runtime, options);
  auto iirFilterHostObject = std::make_shared<IIRFilterNodeHostObject>(context_, iirFilterOptions);
  return jsiutils::createHostObject(
      runtime, iirFilterHostObject, iirFilterHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createBufferSource) {
  const auto options = args[0].asObject(runtime);
  const auto audioBufferSourceOptions =
      audioapi::option_parser::parseAudioBufferSourceOptions(runtime, options);
  auto bufferSourceHostObject =
      std::make_shared<AudioBufferSourceNodeHostObject>(context_, audioBufferSourceOptions);
  return jsiutils::createHostObject(
      runtime, bufferSourceHostObject, bufferSourceHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createStreamSource) {
  const auto options = args[0].asObject(runtime);
  auto streamSourceOptions = audioapi::option_parser::parseStreamSourceOptions(runtime, options);
  auto streamSourceHostObject =
      std::make_shared<StreamSourceNodeHostObject>(context_, streamSourceOptions);
  return jsiutils::createHostObject(
      runtime, streamSourceHostObject, streamSourceHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createBufferQueueSource) {
  const auto options = args[0].asObject(runtime);
  const auto baseAudioBufferSourceOptions =
      audioapi::option_parser::parseBaseAudioBufferSourceOptions(runtime, options);
  auto bufferStreamSourceHostObject = std::make_shared<AudioBufferQueueSourceNodeHostObject>(
      context_, baseAudioBufferSourceOptions);
  return jsiutils::createHostObject(
      runtime, bufferStreamSourceHostObject, bufferStreamSourceHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createPeriodicWave) {
  auto real = jsiutils::typedArrayElements<float>(runtime, args[0]);
  auto imag = jsiutils::typedArrayElements<float>(runtime, args[1]);
  auto length = static_cast<int>(std::min(real.size(), imag.size()));

  auto disableNormalization = args[2].getBool();

  auto complexData = std::vector<std::complex<float>>(length);

  for (int i = 0; i < length; i++) {
    complexData[i] = std::complex<float>(real[i], imag[i]);
  }

  auto periodicWave = context_->createPeriodicWave(complexData, disableNormalization, length);
  auto periodicWaveHostObject = std::make_shared<PeriodicWaveHostObject>(periodicWave);

  return jsi::Object::createFromHostObject(runtime, periodicWaveHostObject);
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createAnalyser) {
  const auto options = args[0].asObject(runtime);
  const auto analyserOptions = audioapi::option_parser::parseAnalyserOptions(runtime, options);
  auto analyserHostObject = std::make_shared<AnalyserNodeHostObject>(context_, analyserOptions);
  return jsiutils::createHostObject(
      runtime, analyserHostObject, analyserHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createConvolver) {
  const auto options = args[0].asObject(runtime);
  const auto convolverOptions = audioapi::option_parser::parseConvolverOptions(runtime, options);
  auto convolverHostObject = std::make_shared<ConvolverNodeHostObject>(context_, convolverOptions);
  // getMemoryPressure() already folds in the IR buffer if one was passed
  // via options (the HO tracks `irBytes_` when `setBuffer` runs from its ctor).
  return jsiutils::createHostObject(
      runtime, convolverHostObject, convolverHostObject->getMemoryPressure());
}

JSI_HOST_FUNCTION_IMPL(BaseAudioContextHostObject, createWaveShaper) {
  const auto options = args[0].asObject(runtime);
  const auto waveShaperOptions = audioapi::option_parser::parseWaveShaperOptions(runtime, options);
  auto waveShaperHostObject =
      std::make_shared<WaveShaperNodeHostObject>(context_, waveShaperOptions);
  return jsiutils::createHostObject(
      runtime, waveShaperHostObject, waveShaperHostObject->getMemoryPressure());
}
} // namespace audioapi
