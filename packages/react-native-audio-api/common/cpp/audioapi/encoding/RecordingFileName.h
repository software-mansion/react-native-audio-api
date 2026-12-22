#pragma once

#include <audioapi/utils/Result.hpp>

#include <cstddef>
#include <memory>
#include <string>

namespace audioapi::encoding {
class AudioFileProperties;
} // namespace audioapi::encoding

namespace audioapi::encoding::recording_file_name {

/// Local-time stamp that keeps generated names apart between sessions.
std::string sessionTimestamp();

/// The stem every file of one recording session is built from. Resolved once per session
std::string sessionStem(const std::shared_ptr<encoding::AudioFileProperties> &properties);

/// The stem of one rotated segment. @p segmentIndex is 1-based and zero-padded
std::string segmentStem(const std::string &sessionStem, size_t segmentIndex);

/// Rejects a user-chosen file name that cannot produce a usable file. An empty name is valid:
/// the session then generates one.
Result<NoneType, std::string> validateFileName(const std::string &fileName);

} // namespace audioapi::encoding::recording_file_name
