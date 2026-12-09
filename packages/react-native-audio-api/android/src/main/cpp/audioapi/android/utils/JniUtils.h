#pragma once

#include <audioapi/system/SystemError.h>
#include <audioapi/system/SystemTypes.h>
#include <fbjni/fbjni.h>

#include <exception>
#include <optional>
#include <string>
#include <utility>

/// Calls into Kotlin and the values they take, for the library's native-to-Kotlin bridges.
namespace audioapi::android::jni_utils {

/// The message of the Kotlin exception rather than `what()`, which prefixes its class.
std::string messageOf(const facebook::jni::JniException &exception);

/// @returns why @p call failed, if it threw.
template <typename Call>
std::optional<std::string> failureOf(Call &&call) {
  try {
    std::forward<Call>(call)();
  } catch (const facebook::jni::JniException &exception) {
    return messageOf(exception);
  } catch (const std::exception &exception) {
    return exception.what();
  }
  return std::nullopt;
}

/// Runs @p call, which returns a `T`, attached to the JVM with the app's class loader; a throw
/// becomes the error. Any thread.
template <typename T, typename Call>
SystemResult<T> callJava(Call &&call) {
  std::optional<T> value;
  std::optional<std::string> failure;
  try {
    facebook::jni::ThreadScope::WithClassLoader(
        [&] { failure = failureOf([&] { value.emplace(std::forward<Call>(call)()); }); });
  } catch (const std::exception &exception) {
    failure = exception.what();
  }

  if (failure.has_value()) {
    return Err(SystemError{.message = std::move(*failure)});
  }
  return Ok(std::move(*value));
}

/// Null for nullopt.
facebook::jni::local_ref<jstring> optionalJString(const std::optional<std::string> &value);

/// The JS name of @p value, which the Kotlin enum mirroring `Enum` parses.
template <NamedInJs Enum>
facebook::jni::local_ref<jstring> jsNameJString(Enum value) {
  return facebook::jni::make_jstring(std::string(toJsName(value)));
}

/// Null for nullopt.
template <NamedInJs Enum>
facebook::jni::local_ref<jstring> optionalJsNameJString(std::optional<Enum> value) {
  if (!value.has_value()) {
    return nullptr;
  }
  return jsNameJString(*value);
}

} // namespace audioapi::android::jni_utils
