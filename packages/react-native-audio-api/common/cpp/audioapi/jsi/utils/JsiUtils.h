#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/utils/Result.hpp>

#include <jsi/jsi.h>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

namespace audioapi {
struct FileInfo;
} // namespace audioapi

namespace audioapi::encoding {
struct EncodedFileInfo;
} // namespace audioapi::encoding

namespace audioapi::jsiutils {

using namespace facebook;

std::string argToString(
    jsi::Runtime &runtime,
    const jsi::Value *args,
    size_t count,
    size_t index,
    const std::string &defaultValue = "");

[[noreturn]] void
throwException(jsi::Runtime &runtime, const char *name, const std::string &message);

/// The `Result` shape the TS layer reads: `{status: 'success'}` or `{status: 'error', message}`.
jsi::Object toJsResult(jsi::Runtime &runtime, const Result<NoneType, std::string> &result);

/// An optional JS argument or property that was left out: `undefined` or `null`.
inline bool isAbsent(const jsi::Value &value) {
  return value.isUndefined() || value.isNull();
}

inline jsi::Value toJsiValue(jsi::Runtime &runtime, const std::string &value) {
  return jsi::String::createFromUtf8(runtime, value);
}

inline jsi::Value toJsiValue(jsi::Runtime & /*runtime*/, NoneType /*value*/) {
  return jsi::Value::undefined();
}

/// A JS boolean for `bool`, a JS number for every other arithmetic type.
template <typename Primitive>
  requires std::is_arithmetic_v<Primitive>
jsi::Value toJsiValue(jsi::Runtime & /*runtime*/, Primitive value) {
  if constexpr (std::is_same_v<Primitive, bool>) {
    return {value};
  } else {
    return {static_cast<double>(value)};
  }
}

/// A JS `AudioBuffer` sharing @p buffer's channels, or `null` for no buffer.
jsi::Value toJsiValue(jsi::Runtime &runtime, const std::shared_ptr<AudioBuffer> &buffer);

/// The JS `FileInfo` that `AudioRecorder.stop()` and `consumeLastRecordingResult()` return.
jsi::Object toJsiValue(jsi::Runtime &runtime, const FileInfo &info);

/// The JS `EncodedFileInfo` that `encodeAudioData` returns.
jsi::Object toJsiValue(jsi::Runtime &runtime, const encoding::EncodedFileInfo &info);

/// A JS value built later, on the JS thread, from what it captures.
using JsValueFactory = std::function<jsi::Value(jsi::Runtime &)>;

inline jsi::Value toJsiValue(jsi::Runtime &runtime, const JsValueFactory &makeValue) {
  return makeValue(runtime);
}

/// `null` for no value.
template <typename T>
jsi::Value toJsiValue(jsi::Runtime &runtime, const std::optional<T> &value) {
  return value.has_value() ? toJsiValue(runtime, *value) : jsi::Value::null();
}

/// The JS object for @p hostObject, telling the JS GC how much native memory it keeps alive.
jsi::Object createHostObject(
    jsi::Runtime &runtime,
    std::shared_ptr<jsi::HostObject> hostObject,
    size_t memoryPressure);

/// @param properties `{name, value}` pairs; a value is anything `jsi::Value` converts from
/// (`double`, `int`, `bool`, a moved `jsi::Object`, or `toJsiValue` of a string).
jsi::Object makeObject(
    jsi::Runtime &runtime,
    std::initializer_list<std::pair<const char *, jsi::Value>> properties = {});

/// @throws jsi::JSError when the value is not an object, or the view does not lie entirely inside
/// its buffer or is not aligned to `Element`. JS can pass any value, a view of another element
/// type, and can shadow the built-in `buffer`, `byteOffset` and `byteLength` getters with own
/// properties of any value.
template <typename Element>
std::span<Element> typedArrayElements(jsi::Runtime &runtime, const jsi::Value &typedArray) {
  if (!typedArray.isObject()) {
    throwException(runtime, "TypeError", "Expected a typed array");
  }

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
