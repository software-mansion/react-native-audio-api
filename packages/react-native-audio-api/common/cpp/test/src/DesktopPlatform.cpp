#include <audioapi/decoding/PlatformDecoder.h>
#include <audioapi/encoding/PlatformEncoder.h>
#include <audioapi/encoding/PlatformFilePath.h>
#include <audioapi/encoding/concat/PlatformRemux.h>

#include <memory>
#include <span>
#include <string>
#include <vector>

/// The platform functions for desktop builds, which have no system codecs or recording directory:
/// the C++ tests and the WPT addon (wpt_tests/CMakeLists.txt).

namespace audioapi::decoding {

std::unique_ptr<PlatformDecoder> createPlatformDecoder() {
  return nullptr;
}

bool prefersPlatformDecoder() {
  return false;
}

} // namespace audioapi::decoding

namespace audioapi::encoding {

std::unique_ptr<AudioEncoder> createPlatformEncoder(const EncoderSettings & /*settings*/) {
  return nullptr;
}

std::span<const AudioFileProperties::FileFormat> platformEncoderFormats() {
  return {};
}

Result<std::string, std::string> resolvePlatformFilePath(
    const std::shared_ptr<AudioFileProperties> & /*properties*/,
    const std::string & /*fileName*/) {
  return Err("File path resolution requires iOS or Android.");
}

Result<std::string, std::string> remuxOnPlatform(
    const std::vector<std::string> & /*inputPaths*/,
    const std::string & /*outputPath*/) {
  return Err("concatAudioFiles remux requires iOS or Android.");
}

} // namespace audioapi::encoding
