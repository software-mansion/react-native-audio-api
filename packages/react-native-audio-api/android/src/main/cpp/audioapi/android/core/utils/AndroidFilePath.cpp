#include <android/log.h>
#include <audioapi/android/core/utils/AndroidFilePath.h>
#include <audioapi/android/system/NativeFileInfo.hpp>
#include <audioapi/encoding/AudioFileProperties.h>
#include <filesystem>
#include <format>
#include <memory>
#include <string>

namespace audioapi::android::encoding {

namespace {

Result<NoneType, std::string> createDirectoryIfNotExists(const std::string &directoryPath) {
  std::error_code ec;

  if (std::filesystem::exists(directoryPath, ec)) {
    return Ok(None);
  }

  bool created = std::filesystem::create_directories(directoryPath, ec);

  if (!created) {
    return Err("Failed to create directory: " + directoryPath);
  }

  if (ec) {
    return Err(ec.message());
  }

  return Ok(None);
}

std::string getDirectory(
    const std::shared_ptr<audioapi::encoding::AudioFileProperties> &properties) {
  if (!properties ||
      properties->path.directory == audioapi::encoding::AudioFileProperties::FileDirectory::Cache) {
    return NativeFileInfo::getCacheDir();
  }
  return NativeFileInfo::getFilesDir();
}

} // namespace

ResolveFilePathResult resolveFilePath(
    const std::shared_ptr<audioapi::encoding::AudioFileProperties> &properties,
    const std::string &fileName) {
  std::string directoryPath = getDirectory(properties);
  if (properties && !properties->path.subDirectory.empty()) {
    directoryPath = std::format("{}/{}", directoryPath, properties->path.subDirectory);
  }

  return createDirectoryIfNotExists(directoryPath).map([&] {
    return std::format("{}/{}", directoryPath, fileName);
  });
}

} // namespace audioapi::android::encoding
