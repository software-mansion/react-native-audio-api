#pragma once

#include <audioapi/system/SystemError.h>
#include <audioapi/system/SystemTypes.h>

#include <jsi/jsi.h>
#include <string>
#include <vector>

/// Converts `AudioSystem`'s values from and to the JS shapes of `src/system/types.ts`.
namespace audioapi::system_parser {

using namespace facebook;

/// @param what The value's name, for the error message.
/// @throws jsi::JSError when @p value is not one of `Enum`'s JS names.
template <NamedInJs Enum>
Enum parseEnum(jsi::Runtime &runtime, const jsi::Value &value, const char *what) {
  auto name = value.asString(runtime).utf8(runtime);
  if (auto parsed = fromJsName<Enum>(name)) {
    return *parsed;
  }
  throw jsi::JSError(runtime, "Invalid " + std::string(what) + ": " + name);
}

/// Missing fields take the defaults of `IOSSessionOptions`.
IOSSessionOptions parseIOSOptions(jsi::Runtime &runtime, const jsi::Value &value);

AndroidSessionOptions parseAndroidOptions(jsi::Runtime &runtime, const jsi::Value &value);

/// Keeps scalars and objects of strings; `undefined`, `null` and anything else are left out.
NotificationOptions parseNotificationOptions(jsi::Runtime &runtime, const jsi::Value &value);

jsi::Value toJs(jsi::Runtime &runtime, const AudioDeviceInfo &device);

jsi::Value toJs(jsi::Runtime &runtime, const std::vector<AudioDeviceInfo> &devices);

/// @return A JS `Error` with the error's `name`, and its native error as `nativeErrorInfo`.
jsi::Value toJs(jsi::Runtime &runtime, const SystemError &error);

} // namespace audioapi::system_parser
