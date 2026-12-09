#include <audioapi/HostObjects/system/AudioManagerHostObject.h>
#include <audioapi/HostObjects/system/SystemTypesParser.h>
#include <audioapi/jsi/JsiUtils.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace audioapi {

using system_parser::parseAndroidOptions;
using system_parser::parseEnum;
using system_parser::parseIOSOptions;
using system_parser::parseNotificationOptions;
using system_parser::toJs;

AudioManagerHostObject::AudioManagerHostObject(
    jsi::Runtime *runtime,
    const std::shared_ptr<JsThreadInvoker> &jsInvoker,
    std::shared_ptr<AudioSystem> audioSystem)
    : audioSystem_(std::move(audioSystem)),
      // Detached: a runtime teardown must never wait behind a platform call, which may itself be
      // waiting for the main thread.
      lane_(
          std::make_shared<SerialTaskExecutor>(
              SerialTaskExecutor::DEFAULT_CAPACITY,
              task_offloader::ShutdownPolicy::Detach)),
      promiseVendor_(std::make_shared<PromiseVendor>(runtime, jsInvoker, lane_)) {
  addFunctions(
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, getDevicePreferredSampleRate),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, getSystemVolume),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, setAudioSessionActivity),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, setSystemOptions),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, disableSessionManagement),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, observeAudioInterruptions),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, activelyReclaimSession),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, observeVolumeChanges),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, getDevicesInfo),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, setInputDevice),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, setCommunicationDevice),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, getCommunicationDevice),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, showNotification),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, hideNotification),
      JSI_EXPORT_FUNCTION(AudioManagerHostObject, isNotificationActive));
}

namespace {

template <typename T, typename ToJs>
void settle(const Promise &promise, SystemResult<T> &&result, const ToJs &toJsValue) {
  if (result.is_err()) {
    promise.reject([error = std::move(result).unwrap_err()](jsi::Runtime &runtime) {
      return toJs(runtime, error);
    });
    return;
  }
  promise.resolve([value = std::move(result).unwrap(), toJsValue](jsi::Runtime &runtime) {
    return toJsValue(runtime, value);
  });
}

} // namespace

template <typename T, typename Call, typename ToJs>
jsi::Value AudioManagerHostObject::promiseFor(Call &&call, ToJs &&toJsValue) {
  return promiseVendor_->createAsyncPromise(
      [call = std::forward<Call>(call), toJsValue = std::forward<ToJs>(toJsValue)](
          Promise &&promise) mutable { settle<T>(promise, call(), toJsValue); });
}

template <typename Call>
void AudioManagerHostObject::runOnLane(Call &&call) {
  lane_->schedule(std::forward<Call>(call));
}

namespace {
/// @return A `map_err` step that gives the rejected JS error the name @p name.
auto withErrorName(std::string name) {
  return [name = std::move(name)](SystemError error) {
    error.name = name;
    return error;
  };
}

const auto undefinedToJs = [](jsi::Runtime &, const NoneType &) {
  return jsi::Value::undefined();
};
} // namespace

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, getDevicePreferredSampleRate) {
  return audioSystem_->devicePreferredSampleRate();
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, getSystemVolume) {
  return audioSystem_->systemVolume();
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, setAudioSessionActivity) {
  auto enabled = args[0].getBool();
  return promiseFor<NoneType>(
      [system = audioSystem_, enabled] {
        return system->setAudioSessionActivity(enabled).map_err(
            withErrorName("SessionActivationError"));
      },
      undefinedToJs);
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, setSystemOptions) {
  runOnLane([system = audioSystem_,
             ios = parseIOSOptions(runtime, args[0]),
             android = parseAndroidOptions(runtime, args[1])] {
    system->setSystemOptions(ios, android);
  });
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, disableSessionManagement) {
  runOnLane([system = audioSystem_] { system->disableSessionManagement(); });
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, observeAudioInterruptions) {
  runOnLane(
      [system = audioSystem_,
       focusType = parseEnum<AudioFocusType>(runtime, args[0], "focus type"),
       enabled = args[1].getBool()] { system->observeAudioInterruptions(focusType, enabled); });
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, activelyReclaimSession) {
  runOnLane([system = audioSystem_, enabled = args[0].getBool()] {
    system->activelyReclaimSession(enabled);
  });
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, observeVolumeChanges) {
  runOnLane([system = audioSystem_, enabled = args[0].getBool()] {
    system->observeVolumeChanges(enabled);
  });
  return jsi::Value::undefined();
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, getDevicesInfo) {
  return promiseFor<AudioDevicesInfo>(
      [system = audioSystem_] { return system->getDevicesInfo(); },
      [](jsi::Runtime &runtime, const AudioDevicesInfo &devices) {
        jsi::Object object(runtime);
        object.setProperty(runtime, "availableInputs", toJs(runtime, devices.availableInputs));
        object.setProperty(runtime, "availableOutputs", toJs(runtime, devices.availableOutputs));
        object.setProperty(runtime, "currentInputs", toJs(runtime, devices.currentInputs));
        object.setProperty(runtime, "currentOutputs", toJs(runtime, devices.currentOutputs));
        return jsi::Value(runtime, object);
      });
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, setInputDevice) {
  std::optional<std::string> deviceId;
  if (args[0].isString()) {
    deviceId = args[0].getString(runtime).utf8(runtime);
  }
  return promiseFor<NoneType>(
      [system = audioSystem_, deviceId = std::move(deviceId)] {
        return system->setInputDevice(deviceId);
      },
      undefinedToJs);
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, setCommunicationDevice) {
  return promiseFor<NoneType>(
      [system = audioSystem_,
       device = parseEnum<CommunicationDevice>(runtime, args[0], "communication device")] {
        return system->setCommunicationDevice(device);
      },
      undefinedToJs);
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, getCommunicationDevice) {
  return promiseFor<std::optional<AudioDeviceInfo>>(
      [system = audioSystem_] { return system->getCommunicationDevice(); },
      [](jsi::Runtime &runtime, const std::optional<AudioDeviceInfo> &device) {
        return device.has_value() ? toJs(runtime, *device) : jsi::Value::null();
      });
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, showNotification) {
  return promiseFor<NoneType>(
      [system = audioSystem_,
       type = parseEnum<NotificationType>(runtime, args[0], "notification type"),
       key = args[1].asString(runtime).utf8(runtime),
       options = parseNotificationOptions(runtime, args[2])] {
        return system->showNotification(type, key, options).map_err(withErrorName("AudioApiError"));
      },
      undefinedToJs);
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, hideNotification) {
  return promiseFor<NoneType>(
      [system = audioSystem_, key = args[0].asString(runtime).utf8(runtime)] {
        return system->hideNotification(key).map_err(withErrorName("AudioApiError"));
      },
      undefinedToJs);
}

JSI_HOST_FUNCTION_IMPL(AudioManagerHostObject, isNotificationActive) {
  return promiseFor<bool>(
      [system = audioSystem_, key = args[0].asString(runtime).utf8(runtime)] {
        // A failed query reads as inactive.
        auto isActive = system->isNotificationActive(key);
        return SystemResult<bool>(Ok(isActive.is_ok() && std::move(isActive).unwrap()));
      },
      [](jsi::Runtime &, bool isActive) { return jsi::Value(isActive); });
}

} // namespace audioapi
