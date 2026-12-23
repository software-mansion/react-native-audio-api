#pragma once

#include <string>

namespace audioapi::encoding {

/// @brief The one file `encodeAudioData` wrote; mirrors the JS `EncodedFileInfo`.
struct EncodedFileInfo {
  /// file:// URI of the file.
  std::string path;
  /// In megabytes.
  double size = 0.0;
  /// In seconds.
  double duration = 0.0;
};

} // namespace audioapi::encoding
