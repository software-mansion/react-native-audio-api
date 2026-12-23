#pragma once

#include <audioapi/encoding/AudioEncoder.h>
#include <audioapi/encoding/AudioFileProperties.h>

#include <memory>
#include <span>

namespace audioapi::encoding {

/// The platform's system encoder, not open yet, or nullptr where there is none.
/// @note Defined by each platform, like `createPlatformAudioPlayer()`.
[[nodiscard]] std::unique_ptr<AudioEncoder> createPlatformEncoder(const EncoderSettings &settings);

/// The file formats the system encoder writes, empty where there is none.
/// @note Defined by each platform, like `createPlatformAudioPlayer()`.
[[nodiscard]] std::span<const AudioFileProperties::FileFormat> platformEncoderFormats();

} // namespace audioapi::encoding
