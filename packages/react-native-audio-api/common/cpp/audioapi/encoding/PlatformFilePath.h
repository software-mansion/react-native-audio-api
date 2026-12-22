#pragma once

#include <audioapi/utils/Result.hpp>

#include <memory>
#include <string>

namespace audioapi::encoding {

class AudioFileProperties;

/// Places @p fileName in the recording directory @p properties select, creating it.
/// @note Defined by each platform, like `createPlatformAudioPlayer()`.
[[nodiscard]] Result<std::string, std::string> resolvePlatformFilePath(
    const std::shared_ptr<AudioFileProperties> &properties,
    const std::string &fileName);

} // namespace audioapi::encoding
