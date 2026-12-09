#include <audioapi/jsi/JsiUtils.h>
#include <optional>
#include <string>
#include <utility>

namespace audioapi::jsiutils {

using namespace facebook;

[[noreturn]] void
throwException(jsi::Runtime &runtime, const char *name, const std::string &message) {
  auto errorConstructor = runtime.global().getPropertyAsFunction(runtime, "Error");
  auto error =
      errorConstructor.callAsConstructor(runtime, jsi::String::createFromUtf8(runtime, message));
  auto errorObject = error.asObject(runtime);
  errorObject.setProperty(runtime, "name", jsi::String::createFromUtf8(runtime, name));
  throw jsi::JSError(runtime, std::move(error));
}

jsi::Object toJsResult(jsi::Runtime &runtime, const Result<NoneType, std::string> &result) {
  auto jsResult = jsi::Object(runtime);
  jsResult.setProperty(
      runtime,
      "status",
      jsi::String::createFromUtf8(runtime, result.is_ok() ? "success" : "error"));
  if (result.is_err()) {
    jsResult.setProperty(
        runtime, "message", jsi::String::createFromUtf8(runtime, result.unwrap_err()));
  }
  return jsResult;
}

std::optional<std::string>
optionalString(jsi::Runtime &runtime, const jsi::Object &object, const char *key) {
  auto value = object.getProperty(runtime, key);
  if (!value.isString()) {
    return std::nullopt;
  }
  return value.getString(runtime).utf8(runtime);
}

std::optional<bool>
optionalBool(jsi::Runtime &runtime, const jsi::Object &object, const char *key) {
  auto value = object.getProperty(runtime, key);
  if (!value.isBool()) {
    return std::nullopt;
  }
  return value.getBool();
}

} // namespace audioapi::jsiutils
