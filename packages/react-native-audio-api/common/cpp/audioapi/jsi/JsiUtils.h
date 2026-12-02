#pragma once

#include <audioapi/utils/Result.hpp>

#include <jsi/jsi.h>
#include <span>
#include <string>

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

template <typename Element>
std::span<Element> typedArrayElements(jsi::Runtime &runtime, const jsi::Value &typedArray) {
  auto view = typedArray.getObject(runtime);
  auto buffer = view.getPropertyAsObject(runtime, "buffer").getArrayBuffer(runtime);
  auto byteOffset = static_cast<size_t>(view.getProperty(runtime, "byteOffset").getNumber());
  auto byteLength = static_cast<size_t>(view.getProperty(runtime, "byteLength").getNumber());
  return {
      reinterpret_cast<Element *>(buffer.data(runtime) + byteOffset), byteLength / sizeof(Element)};
}

} // namespace audioapi::jsiutils
