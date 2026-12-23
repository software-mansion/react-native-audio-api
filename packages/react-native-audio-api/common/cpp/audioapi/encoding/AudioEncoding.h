#pragma once

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/encoding/AudioFileProperties.h>
#include <audioapi/encoding/EncodedFileInfo.h>
#include <audioapi/encoding/PlatformFileBackend.h>
#include <audioapi/utils/Result.hpp>

#include <memory>
#include <string>
#include <vector>

namespace audioapi::encoding {

using EncodeAudioDataResult = Result<EncodedFileInfo, std::string>;

/// Encodes @p buffers, back to back, into one file described by @p properties: its format,
/// sample rate, channel count and location. A sample rate or channel count of 0 takes the first
/// buffer's, capped at what a file can hold. Buffers may differ in sample rate and channel count;
/// the encoder resamples and remixes each to the file's. A failure leaves no file behind.
[[nodiscard]] EncodeAudioDataResult encodeAudioData(
    const std::vector<std::shared_ptr<const AudioBuffer>> &buffers,
    const std::shared_ptr<AudioFileProperties> &properties,
    const PlatformFileBackend &backend = *platformFileBackend());

} // namespace audioapi::encoding
