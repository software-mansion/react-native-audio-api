#pragma once

#include <audioapi/utils/Result.hpp>

#include <jsi/jsi.h>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace audioapi::jsiutils {

using namespace facebook;

[[noreturn]] void
throwException(jsi::Runtime &runtime, const char *name, const std::string &message);

/// @return The property @p key of @p object; nullopt when it is not a string.
std::optional<std::string>
optionalString(jsi::Runtime &runtime, const jsi::Object &object, const char *key);

/// @return The property @p key of @p object; nullopt when it is not a boolean.
std::optional<bool> optionalBool(jsi::Runtime &runtime, const jsi::Object &object, const char *key);

/// The `Result` shape the TS layer reads: `{status: 'success'}` or `{status: 'error', message}`.
jsi::Object toJsResult(jsi::Runtime &runtime, const Result<NoneType, std::string> &result);

/// @throws jsi::JSError when the view does not lie entirely inside its buffer or is not aligned to
/// `Element`. JS can pass a view of another element type, and can shadow the built-in `buffer`,
/// `byteOffset` and `byteLength` getters with own properties of any value.
template <typename Element>
std::span<Element> typedArrayElements(jsi::Runtime &runtime, const jsi::Value &typedArray) {
  auto view = typedArray.getObject(runtime);
  auto bufferObject = view.getPropertyAsObject(runtime, "buffer");
  auto byteOffset = view.getProperty(runtime, "byteOffset").asNumber();
  auto byteLength = view.getProperty(runtime, "byteLength").asNumber();
  if (!bufferObject.isArrayBuffer(runtime)) {
    throwException(runtime, "TypeError", "Typed array is not backed by an ArrayBuffer");
  }

  auto buffer = bufferObject.getArrayBuffer(runtime);
  bool liesInsideBuffer = byteOffset >= 0 && byteLength >= 0 &&
      byteOffset + byteLength <= static_cast<double>(buffer.size(runtime));
  if (!liesInsideBuffer) {
    throwException(runtime, "RangeError", "Typed array exceeds the bounds of its buffer");
  }

  auto *firstByte = buffer.data(runtime) + static_cast<size_t>(byteOffset);
  if (reinterpret_cast<uintptr_t>(firstByte) % alignof(Element) != 0) {
    throwException(runtime, "RangeError", "Typed array is not aligned to its element type");
  }

  return {
      reinterpret_cast<Element *>(firstByte), static_cast<size_t>(byteLength) / sizeof(Element)};
}

} // namespace audioapi::jsiutils
