#pragma once

#include <audioapi/HostObjects/AudioConsumerHostObject.h>
#include <audioapi/HostObjects/AudioContextHostObject.h>
#include <audioapi/HostObjects/OfflineAudioContextHostObject.h>
#ifndef RN_AUDIO_API_AUDIO_RECORDER_DISABLED
#include <audioapi/HostObjects/inputs/AudioRecorderHostObject.h>
#endif
#include <audioapi/HostObjects/sources/AudioBufferHostObject.h>
#include <audioapi/HostObjects/utils/AudioDecoderHostObject.h>
#include <audioapi/HostObjects/utils/AudioEncoderHostObject.h>
#include <audioapi/HostObjects/utils/AudioFileUtilsHostObject.h>
#include <audioapi/HostObjects/utils/JsEnumParser.h>
#include <audioapi/core/AudioContext.h>
#include <audioapi/core/OfflineAudioContext.h>
#include <audioapi/core/inputs/AudioRecorder.h>
#include <audioapi/core/inputs/RecordingSessionManager.h>
#include <audioapi/core/utils/AudioRecorderCallback.h>
#include <audioapi/jsi/JsiPromise.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/AudioRecorderOptions.h>

#include <audioapi/HostObjects/events/AudioEventHandlerRegistryHostObject.h>
#include <audioapi/HostObjects/system/AudioManagerHostObject.h>
#include <audioapi/events/IAudioEventHandlerRegistry.h>
#include <audioapi/system/AudioSystem.h>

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
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry,
      const std::shared_ptr<AudioSystem> &audioSystem) {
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

    auto audioManagerHostObject =
        std::make_shared<AudioManagerHostObject>(jsiRuntime, jsInvoker, audioSystem);
    jsiRuntime->global().setProperty(
        *jsiRuntime,
        "__AudioManager",
        jsi::Object::createFromHostObject(*jsiRuntime, audioManagerHostObject));
  }

 private:
  static jsi::Function getCreateAudioContextFunction(
      jsi::Runtime *jsiRuntime,
      const std::shared_ptr<JsThreadInvoker> &jsInvoker,
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry) {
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
                js_enum_parser::latencyHintFromString(args[1].getString(runtime).utf8(runtime));
          }

          auto androidOutputProfile = AndroidOutputProfile::Media;
          if (count > 2 && args[2].isString()) {
            androidOutputProfile = js_enum_parser::androidOutputProfileFromString(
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
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry) {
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
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry) {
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
      const std::shared_ptr<IAudioEventHandlerRegistry> &audioEventHandlerRegistry) {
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
              ? AudioRecorderOptions::CreateFromJSIValue(runtime, args[0])
              : AudioRecorderOptions::CreateFromJSIValue(runtime, jsi::Value::undefined());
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

          return result->toJSIValue(runtime);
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
