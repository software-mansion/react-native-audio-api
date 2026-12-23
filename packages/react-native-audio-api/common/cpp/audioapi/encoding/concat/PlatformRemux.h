#pragma once

#include <audioapi/utils/Result.hpp>

#include <string>
#include <vector>

namespace audioapi::encoding {

/// Joins AAC-in-M4A/MP4 files with the platform's media APIs.
/// @note Defined by each platform, like `createPlatformAudioPlayer()`.
[[nodiscard]] Result<std::string, std::string> remuxOnPlatform(
    const std::vector<std::string> &inputPaths,
    const std::string &outputPath);

} // namespace audioapi::encoding
