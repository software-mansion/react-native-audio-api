#pragma once

#include <audioapi/utils/Result.hpp>

#include <cstdint>
#include <optional>
#include <string>

namespace audioapi {

/// The OS error behind a failure, for the JS error's `nativeErrorInfo`.
struct NativeErrorInfo {
  int64_t code;
  std::string domain;
  std::string description;
};

/// How an `AudioSystem` call failed; `AudioManagerHostObject` rejects with it as a JS error.
struct SystemError {
  std::string message;
  std::optional<NativeErrorInfo> nativeError;
  /// The JS error's `name`.
  std::string name = "Error";
};

/// The failure of a call from a runtime that is no longer the current one
/// (`AudioClientLease::lockIfCurrent`).
inline SystemError notCurrentRuntimeError() {
  return SystemError{.message = "The audio system has been invalidated"};
}

template <typename T>
using SystemResult = Result<T, SystemError>;

} // namespace audioapi
