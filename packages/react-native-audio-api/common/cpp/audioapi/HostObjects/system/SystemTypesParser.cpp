#include <audioapi/HostObjects/system/SystemTypesParser.h>
#include <audioapi/jsi/JsiUtils.h>

#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace audioapi::system_parser {

using jsiutils::optionalBool;
using jsiutils::optionalString;

namespace {

/// @return nullopt when the property @p key is missing (`undefined` or `null`).
/// @throws jsi::JSError when it is not one of `Enum`'s JS names.
template <typename Enum>
std::optional<Enum>
optionalEnum(jsi::Runtime &runtime, const jsi::Object &object, const char *key) {
  auto value = object.getProperty(runtime, key);
  if (value.isUndefined() || value.isNull()) {
    return std::nullopt;
  }
  return parseEnum<Enum>(runtime, value, key);
}

} // namespace

IOSSessionOptions parseIOSOptions(jsi::Runtime &runtime, const jsi::Value &value) {
  IOSSessionOptions options;
  if (!value.isObject()) {
    return options;
  }

  auto object = value.asObject(runtime);
  options.category = optionalEnum<IOSCategory>(runtime, object, "category");
  options.mode = optionalEnum<IOSMode>(runtime, object, "mode");
  options.allowHaptics = optionalBool(runtime, object, "allowHaptics").value_or(false);
  options.notifyOthersOnDeactivation =
      optionalBool(runtime, object, "notifyOthersOnDeactivation").value_or(true);

  auto categoryOptions = object.getProperty(runtime, "options");
  if (categoryOptions.isObject() && categoryOptions.asObject(runtime).isArray(runtime)) {
    auto array = categoryOptions.asObject(runtime).asArray(runtime);
    for (size_t i = 0; i < array.size(runtime); ++i) {
      options.options.push_back(
          parseEnum<IOSOption>(runtime, array.getValueAtIndex(runtime, i), "option"));
    }
  }
  return options;
}

AndroidSessionOptions parseAndroidOptions(jsi::Runtime &runtime, const jsi::Value &value) {
  if (!value.isObject()) {
    return {};
  }
  auto object = value.asObject(runtime);
  return {
      .mode = optionalEnum<AndroidAudioMode>(runtime, object, "mode"),
      .communicationDevice =
          optionalEnum<CommunicationDevice>(runtime, object, "communicationDevice"),
  };
}

/// Keeps scalars and objects of strings; `undefined`, `null` and anything else are left out.
NotificationOptions parseNotificationOptions(jsi::Runtime &runtime, const jsi::Value &value) {
  NotificationOptions options;
  if (!value.isObject()) {
    return options;
  }

  auto object = value.asObject(runtime);
  auto names = object.getPropertyNames(runtime);
  for (size_t i = 0; i < names.size(runtime); ++i) {
    auto name = names.getValueAtIndex(runtime, i).asString(runtime).utf8(runtime);
    auto field = object.getProperty(runtime, name.c_str());

    if (field.isBool()) {
      options.emplace(name, field.getBool());
    } else if (field.isNumber()) {
      options.emplace(name, field.getNumber());
    } else if (field.isString()) {
      options.emplace(name, field.getString(runtime).utf8(runtime));
    } else if (field.isObject()) {
      auto nested = field.asObject(runtime);
      std::unordered_map<std::string, std::string> strings;
      auto nestedNames = nested.getPropertyNames(runtime);
      for (size_t j = 0; j < nestedNames.size(runtime); ++j) {
        auto nestedName = nestedNames.getValueAtIndex(runtime, j).asString(runtime).utf8(runtime);
        if (auto nestedValue = optionalString(runtime, nested, nestedName.c_str())) {
          strings.emplace(nestedName, std::move(*nestedValue));
        }
      }
      options.emplace(name, std::move(strings));
    }
  }
  return options;
}

jsi::Value toJs(jsi::Runtime &runtime, const AudioDeviceInfo &device) {
  jsi::Object object(runtime);
  object.setProperty(runtime, "id", jsi::String::createFromUtf8(runtime, device.id));
  object.setProperty(runtime, "name", jsi::String::createFromUtf8(runtime, device.name));
  object.setProperty(runtime, "category", jsi::String::createFromUtf8(runtime, device.category));
  return std::move(object);
}

jsi::Value toJs(jsi::Runtime &runtime, const std::vector<AudioDeviceInfo> &devices) {
  auto array = jsi::Array(runtime, devices.size());
  for (size_t i = 0; i < devices.size(); ++i) {
    array.setValueAtIndex(runtime, i, toJs(runtime, devices[i]));
  }
  return std::move(array);
}

jsi::Value toJs(jsi::Runtime &runtime, const SystemError &error) {
  auto jsError = jsi::JSError(runtime, error.message).value().asObject(runtime);
  jsError.setProperty(runtime, "name", jsi::String::createFromUtf8(runtime, error.name));
  if (error.nativeError.has_value()) {
    jsi::Object info(runtime);
    info.setProperty(runtime, "nativeCode", static_cast<double>(error.nativeError->code));
    info.setProperty(
        runtime, "nativeDomain", jsi::String::createFromUtf8(runtime, error.nativeError->domain));
    info.setProperty(
        runtime,
        "nativeDesc",
        jsi::String::createFromUtf8(runtime, error.nativeError->description));
    jsError.setProperty(runtime, "nativeErrorInfo", std::move(info));
  }
  return std::move(jsError);
}

} // namespace audioapi::system_parser
