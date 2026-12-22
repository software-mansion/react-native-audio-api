#include <audioapi/jsi/utils/JsiUtils.h>

#include <audioapi/core/inputs/FileInfo.h>
#include <audioapi/encoding/EncodedFileInfo.h>
#include <audioapi/jsi/audiodata/AudioBufferHostObject.h>

#include <memory>
#include <string>
#include <utility>

namespace audioapi::jsiutils {

using namespace facebook;

std::string argToString(
    jsi::Runtime &runtime,
    const jsi::Value *args,
    size_t count,
    size_t index,
    const std::string &defaultValue) {
  if (index < count && args[index].isString()) {
    return args[index].asString(runtime).utf8(runtime);
  }

  return defaultValue;
}

[[noreturn]] void
throwException(jsi::Runtime &runtime, const char *name, const std::string &message) {
  auto errorConstructor = runtime.global().getPropertyAsFunction(runtime, "Error");
  auto error =
      errorConstructor.callAsConstructor(runtime, jsi::String::createFromUtf8(runtime, message));
  auto errorObject = error.asObject(runtime);
  errorObject.setProperty(runtime, "name", jsi::String::createFromUtf8(runtime, name));
  throw jsi::JSError(runtime, std::move(error));
}

jsi::Object createHostObject(
    jsi::Runtime &runtime,
    std::shared_ptr<jsi::HostObject> hostObject,
    size_t memoryPressure) {
  auto object = jsi::Object::createFromHostObject(runtime, std::move(hostObject));
  object.setExternalMemoryPressure(runtime, memoryPressure);
  return object;
}

jsi::Value toJsiValue(jsi::Runtime &runtime, const std::shared_ptr<AudioBuffer> &buffer) {
  if (buffer == nullptr) {
    return jsi::Value::null();
  }
  return AudioBufferHostObject::createJsObject(runtime, buffer);
}

jsi::Object makeObject(
    jsi::Runtime &runtime,
    std::initializer_list<std::pair<const char *, jsi::Value>> properties) {
  jsi::Object object(runtime);
  for (const auto &[name, value] : properties) {
    object.setProperty(runtime, name, value);
  }
  return object;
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

jsi::Object toJsiValue(jsi::Runtime &runtime, const FileInfo &info) {
  auto paths = jsi::Array(runtime, info.paths.size());
  for (size_t i = 0; i < info.paths.size(); ++i) {
    paths.setValueAtIndex(runtime, i, toJsiValue(runtime, info.paths[i]));
  }

  auto fileInfo = makeObject(
      runtime, {{"paths", std::move(paths)}, {"size", info.size}, {"duration", info.duration}});

  if (!info.incompleteFiles.empty()) {
    auto incompleteFiles = jsi::Array(runtime, info.incompleteFiles.size());
    for (size_t i = 0; i < info.incompleteFiles.size(); ++i) {
      const auto &file = info.incompleteFiles[i];
      incompleteFiles.setValueAtIndex(
          runtime,
          i,
          makeObject(
              runtime,
              {{"path", toJsiValue(runtime, file.path)},
               {"error", toJsiValue(runtime, file.error)}}));
    }
    fileInfo.setProperty(runtime, "incompleteFiles", incompleteFiles);
  }
  return fileInfo;
}

jsi::Object toJsiValue(jsi::Runtime &runtime, const encoding::EncodedFileInfo &info) {
  return makeObject(
      runtime,
      {{"path", toJsiValue(runtime, info.path)}, {"size", info.size}, {"duration", info.duration}});
}

} // namespace audioapi::jsiutils
