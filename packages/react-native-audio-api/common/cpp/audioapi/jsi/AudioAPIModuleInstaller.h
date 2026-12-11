#pragma once

#include <audioapi/jsi/HostObjects/AudioConsumerHostObject.h>
#include <audioapi/jsi/HostObjects/AudioContextHostObject.h>
#include <audioapi/jsi/HostObjects/OfflineAudioContextHostObject.h>
#ifndef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
#include <audioapi/jsi/HostObjects/inputs/AudioRecorderHostObject.h>
#endif
#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/core/AudioContext.h>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/inputs/AudioRecorder.h>
#include <audioapi/core/inputs/AudioRecorderCallback.h>
#include <audioapi/core/inputs/AudioRecorderOptions.h>
#include <audioapi/core/inputs/RecordingSessionManager.h>
#include <audioapi/core/types/EnumParser.h>
#include <audioapi/jsi/HostObjects/sources/AudioBufferHostObject.h>
#include <audioapi/jsi/HostObjects/utils/AudioDecoderHostObject.h>
#include <audioapi/jsi/HostObjects/utils/AudioEncoderHostObject.h>
#include <audioapi/jsi/HostObjects/utils/AudioFileJsi.h>
#include <audioapi/jsi/HostObjects/utils/AudioFileUtilsHostObject.h>
#include <audioapi/jsi/JsiPromise.h>

#include <audioapi/jsi/HostObjects/events/AudioEventHandlerRegistryHostObject.h>
#include <audioapi/jsi/JsAudioEventHandlerRegistry.h>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {

using namespace facebook;

class AudioAPIModuleInstaller {
 public:
  static void injectJSIBindings(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker,
      const std::shared_ptr<JsAudioEventHandlerRegistry> &audioEventHandlerRegistry) {
    auto createAudioContext =
        getCreateAudioContextFunction(jsiRuntime, jsInvoker, audioEventHandlerRegistry);
    auto createAudioRecorder =
        getCreateAudioRecorderFunction(jsiRuntime, jsInvoker, audioEventHandlerRegistry);
    auto createAudioReadyConsumer =
        getCreateAudioReadyConsumerFunction(jsiRuntime, audioEventHandlerRegistry);
    auto createOfflineAudioContext =
        getCreateOfflineAudioContextFunction(jsiRuntime, jsInvoker, audioEventHandlerRegistry);
    auto createAudioBuffer = getCreateAudioBufferFunction(jsiRuntime);
    auto createAudioDecoder = getCreateAudioDecoderFunction(jsiRuntime, jsInvoker);
    auto createAudioEncoder = getCreateAudioEncoderFunction(jsiRuntime, jsInvoker);
    auto createAudioFileUtils = getCreateAudioFileUtilsFunction(jsiRuntime, jsInvoker);
    auto isRecordingOngoing = getIsRecordingOngoingFunction(jsiRuntime);
    auto consumeLastRecordingResult = getConsumeLastRecordingResultFunction(jsiRuntime);

    jsiRuntime->global().setProperty(*jsiRuntime, "__createAudioContext", createAudioContext);
    jsiRuntime->global().setProperty(*jsiRuntime, "__createAudioRecorder", createAudioRecorder);
    jsiRuntime->global().setProperty(
        *jsiRuntime, "__createAudioReadyConsumer", createAudioReadyConsumer);
    jsiRuntime->global().setProperty(
        *jsiRuntime, "__createOfflineAudioContext", createOfflineAudioContext);
    jsiRuntime->global().setProperty(*jsiRuntime, "__createAudioBuffer", createAudioBuffer);
    jsiRuntime->global().setProperty(*jsiRuntime, "__createAudioDecoder", createAudioDecoder);
    jsiRuntime->global().setProperty(*jsiRuntime, "__createAudioEncoder", createAudioEncoder);
    jsiRuntime->global().setProperty(*jsiRuntime, "__createAudioFileUtils", createAudioFileUtils);
    jsiRuntime->global().setProperty(*jsiRuntime, "__isRecordingOngoing", isRecordingOngoing);
    jsiRuntime->global().setProperty(
        *jsiRuntime, "__consumeLastRecordingResult", consumeLastRecordingResult);

    auto audioEventHandlerRegistryHostObject =
        std::make_shared<AudioEventHandlerRegistryHostObject>(audioEventHandlerRegistry);
    jsiRuntime->global().setProperty(
        *jsiRuntime,
        "__AudioEventEmitter",
        jsi::Object::createFromHostObject(*jsiRuntime, audioEventHandlerRegistryHostObject));
  }

 private:
  static jsi::Function getCreateAudioContextFunction(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker,
      const std::shared_ptr<JsAudioEventHandlerRegistry> &audioEventHandlerRegistry) {
    return jsi::Function::createFromHostFunction(
        *jsiRuntime,
        jsi::PropNameID::forAscii(*jsiRuntime, "__createAudioContext"),
        3,
        [jsInvoker, audioEventHandlerRegistry](
            jsi::Runtime &runtime,
            const jsi::Value &thisValue,
            const jsi::Value *args,
            size_t count) -> jsi::Value {
          auto sampleRate = static_cast<float>(args[0].getNumber());

          auto latencyHint = AudioContextLatencyHint::INTERACTIVE;
          if (count > 1 && args[1].isString()) {
            latencyHint =
                enum_parser::latencyHintFromString(args[1].getString(runtime).utf8(runtime));
          }

          auto androidOutputProfile = AndroidOutputProfile::Media;
          if (count > 2 && args[2].isString()) {
            androidOutputProfile = enum_parser::androidOutputProfileFromString(
                args[2].getString(runtime).utf8(runtime));
          }

          auto audioContextHostObject = std::make_shared<AudioContextHostObject>(
              sampleRate,
              androidOutputProfile,
              audioEventHandlerRegistry,
              &runtime,
              jsInvoker,
              latencyHint);

          return jsi::Object::createFromHostObject(runtime, audioContextHostObject);
        });
  }

  static jsi::Function getCreateOfflineAudioContextFunction(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker,
      const std::shared_ptr<JsAudioEventHandlerRegistry> &audioEventHandlerRegistry) {
    return jsi::Function::createFromHostFunction(
        *jsiRuntime,
        jsi::PropNameID::forAscii(*jsiRuntime, "__createOfflineAudioContext"),
        3,
        [jsInvoker, audioEventHandlerRegistry](
            jsi::Runtime &runtime,
            const jsi::Value &thisValue,
            const jsi::Value *args,
            size_t count) -> jsi::Value {
          auto numberOfChannels = static_cast<int>(args[0].getNumber());
          auto length = static_cast<size_t>(args[1].getNumber());
          auto sampleRate = static_cast<float>(args[2].getNumber());

          auto audioContextHostObject = std::make_shared<OfflineAudioContextHostObject>(
              numberOfChannels, length, sampleRate, audioEventHandlerRegistry, &runtime, jsInvoker);

          return jsi::Object::createFromHostObject(runtime, audioContextHostObject);
        });
  }

  static jsi::Function getCreateAudioReadyConsumerFunction(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<JsAudioEventHandlerRegistry> &audioEventHandlerRegistry) {
    return jsi::Function::createFromHostFunction(
        *jsiRuntime,
        jsi::PropNameID::forAscii(*jsiRuntime, "__createAudioReadyConsumer"),
        1,
        [audioEventHandlerRegistry](
            jsi::Runtime &runtime,
            const jsi::Value &thisValue,
            const jsi::Value *args,
            size_t count) -> jsi::Value {
#ifdef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
          throw jsi::JSError(
              runtime,
              "AudioRecorder is unavailable: react-native-audio-api was built with "
              "\"disableAudioRecorder\": true.");
#else
          auto options = args[0].getObject(runtime);
          auto sampleRate =
              static_cast<float>(options.getProperty(runtime, "sampleRate").getNumber());
          auto bufferLength =
              static_cast<size_t>(options.getProperty(runtime, "bufferLength").getNumber());
          auto channelCount =
              static_cast<int>(options.getProperty(runtime, "channelCount").getNumber());
          uint64_t callbackId = std::stoull(
              options.getProperty(runtime, "callbackId").getString(runtime).utf8(runtime));

          auto consumer = std::make_shared<AudioRecorderCallback>(
              audioEventHandlerRegistry, sampleRate, bufferLength, channelCount, callbackId);
          return jsi::Object::createFromHostObject(
              runtime, std::make_shared<AudioConsumerHostObject>(std::move(consumer)));
#endif
        });
  }

  static jsi::Function getCreateAudioRecorderFunction(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker,
      const std::shared_ptr<JsAudioEventHandlerRegistry> &audioEventHandlerRegistry) {
    return jsi::Function::createFromHostFunction(
        *jsiRuntime,
        jsi::PropNameID::forAscii(*jsiRuntime, "__createAudioRecorder"),
        1,
        [jsInvoker, audioEventHandlerRegistry](
            jsi::Runtime &runtime,
            const jsi::Value &thisValue,
            const jsi::Value *args,
            size_t count) -> jsi::Value {
#ifdef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
          throw jsi::JSError(
              runtime,
              "AudioRecorder is unavailable: react-native-audio-api was built with "
              "\"disableAudioRecorder\": true.");
#else
          auto optionsResult = count > 0
              ? option_parser::parseAudioRecorderOptions(runtime, args[0])
              : option_parser::parseAudioRecorderOptions(runtime, jsi::Value::undefined());
          if (optionsResult.is_err()) {
            throw jsi::JSError(runtime, optionsResult.unwrap_err());
          }

          auto audioRecorderHostObject = std::make_shared<AudioRecorderHostObject>(
              audioEventHandlerRegistry, &runtime, jsInvoker, std::move(optionsResult).unwrap());

          auto jsiObject = jsi::Object::createFromHostObject(runtime, audioRecorderHostObject);

          return jsiObject;
#endif
        });
  }

  static jsi::Function getIsRecordingOngoingFunction(jsi::Runtime *jsiRuntime) {
    return jsi::Function::createFromHostFunction(
        *jsiRuntime,
        jsi::PropNameID::forAscii(*jsiRuntime, "__isRecordingOngoing"),
        0,
        [](jsi::Runtime &runtime, const jsi::Value &thisValue, const jsi::Value *args, size_t count)
            -> jsi::Value { return {RecordingSessionManager::global()->isRecordingOngoing()}; });
  }

  static jsi::Function getConsumeLastRecordingResultFunction(jsi::Runtime *jsiRuntime) {
    return jsi::Function::createFromHostFunction(
        *jsiRuntime,
        jsi::PropNameID::forAscii(*jsiRuntime, "__consumeLastRecordingResult"),
        0,
        [](jsi::Runtime &runtime, const jsi::Value &thisValue, const jsi::Value *args, size_t count)
            -> jsi::Value {
          auto result = RecordingSessionManager::global()->consumeLastRecordingResult();
          if (!result.has_value()) {
            return jsi::Value::null();
          }

          return jsiutils::toJsiValue(runtime, *result);
        });
  }

  static jsi::Function getCreateAudioDecoderFunction(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker) {
    return jsi::Function::createFromHostFunction(
        *jsiRuntime,
        jsi::PropNameID::forAscii(*jsiRuntime, "__createAudioDecoder"),
        0,
        [jsInvoker](
            jsi::Runtime &runtime,
            const jsi::Value &thisValue,
            const jsi::Value *args,
            size_t count) -> jsi::Value {
          auto audioDecoderHostObject =
              std::make_shared<AudioDecoderHostObject>(&runtime, jsInvoker);
          return jsi::Object::createFromHostObject(runtime, audioDecoderHostObject);
        });
  }

  static jsi::Function getCreateAudioEncoderFunction(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker) {
    return jsi::Function::createFromHostFunction(
        *jsiRuntime,
        jsi::PropNameID::forAscii(*jsiRuntime, "__createAudioEncoder"),
        0,
        [jsInvoker](
            jsi::Runtime &runtime,
            const jsi::Value &thisValue,
            const jsi::Value *args,
            size_t count) -> jsi::Value {
          auto audioEncoderHostObject =
              std::make_shared<AudioEncoderHostObject>(&runtime, jsInvoker);
          return jsi::Object::createFromHostObject(runtime, audioEncoderHostObject);
        });
  }

  static jsi::Function getCreateAudioFileUtilsFunction(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker) {
    return jsi::Function::createFromHostFunction(
        *jsiRuntime,
        jsi::PropNameID::forAscii(*jsiRuntime, "__createAudioFileUtils"),
        0,
        [jsInvoker](
            jsi::Runtime &runtime,
            const jsi::Value &thisValue,
            const jsi::Value *args,
            size_t count) -> jsi::Value {
          auto audioFileUtilsHostObject =
              std::make_shared<AudioFileUtilsHostObject>(&runtime, jsInvoker);
          return jsi::Object::createFromHostObject(runtime, audioFileUtilsHostObject);
        });
  }

  static jsi::Function getCreateAudioBufferFunction(jsi::Runtime *jsiRuntime) {
    return jsi::Function::createFromHostFunction(
        *jsiRuntime,
        jsi::PropNameID::forAscii(*jsiRuntime, "__createAudioBuffer"),
        3,
        [](jsi::Runtime &runtime, const jsi::Value &thisValue, const jsi::Value *args, size_t count)
            -> jsi::Value {
          auto numberOfChannels = static_cast<int>(args[0].getNumber());
          auto length = static_cast<size_t>(args[1].getNumber());
          auto sampleRate = static_cast<float>(args[2].getNumber());

          auto audioBuffer = std::make_shared<AudioBuffer>(length, numberOfChannels, sampleRate);
          return AudioBufferHostObject::createJsObject(runtime, audioBuffer);
        });
  }
};

} // namespace audioapi
