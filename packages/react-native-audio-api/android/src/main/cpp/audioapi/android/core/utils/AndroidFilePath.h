#pragma once

#include <audioapi/utils/Result.hpp>

#include <memory>
#include <string>

namespace audioapi::encoding {
class AudioFileProperties;
} // namespace audioapi::encoding

namespace audioapi::android::encoding {

using ResolveFilePathResult = Result<std::string, std::string>;

/// Resolves the absolute output path for a recording, creating the target directory.
[[nodiscard]] ResolveFilePathResult resolveFilePath(
    const std::shared_ptr<audioapi::encoding::AudioFileProperties> &properties,
    const std::string &fileName);

} // namespace audioapi::android::encoding
