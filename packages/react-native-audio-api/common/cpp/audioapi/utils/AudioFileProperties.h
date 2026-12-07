#pragma once

#include <audioapi/utils/AudioLayout.h>
#include <audioapi/utils/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace facebook::jsi {
class Runtime;
class Value;
} // namespace facebook::jsi

namespace audioapi {

class AudioFileProperties {
 public:
  enum class FileDirectory : std::uint8_t {
    Document = 0,
    Cache = 1,
  };

  // Values must stay in sync with the TypeScript `FileFormat` enum in src/types.ts.
  // Each value maps to a concrete container+codec via EncoderCapabilities.
  // Availability is platform-dependent (see encoder_capabilities::isSupported).
  enum class FileFormat : std::uint8_t {
    WAV,
    CAF,
    M4A,
    ADTS,
    FLAC,
    AIFF,
    ALAC,
    OPUS_OGG,
    OPUS_WEBM,
    VORBIS_WEBM,
    ULAW,
    ALAW,
  };

  enum class IOSAudioQuality : std::uint8_t {
    Min = 0,
    Low = 1,
    Medium = 2,
    High = 3,
    Max = 4,
  };

  enum class BitDepth : std::uint8_t {
    Bit16 = 0,
    Bit24 = 1,
    Bit32 = 2,
  };

  struct PathConfig {
    FileDirectory directory;
    std::string subDirectory;
    std::string fileName;

    /// The file name rules, and that directory holds a FileDirectory value.
    [[nodiscard]] Result<NoneType, std::string> validate() const;
  };

  /// Most channels a file in @p format can hold: MAX_CHANNEL_COUNT for uncompressed formats (WAV,
  /// CAF, AIFF, µ-law, a-law), 6 for ADTS, whose header has no 7-channel configuration, and 7.1
  /// (8) for every other codec.
  static int maxChannelCount(FileFormat format);
  /// The highest rate the iOS and Android system encoders accept (AAC caps at 48 kHz).
  static constexpr float MAX_FILE_SAMPLE_RATE = 48000.0F;

  struct EncodingConfig {
    FileFormat format;
    size_t bitRate;
    BitDepth bitDepth;
    int flacCompressionLevel;
    IOSAudioQuality iosAudioQuality;

    /// Every enum holds one of its values, and the FLAC level is within 0-8. Whether this
    /// platform can write the format is not checked here.
    [[nodiscard]] Result<NoneType, std::string> validate() const;
  };

  struct WriterConfig {
    size_t rotateIntervalBytes;
    int androidFlushIntervalMs;
  };

  AudioFileProperties(
      PathConfig path,
      AudioLayout fileLayout,
      EncodingConfig encoding,
      WriterConfig writer);

  /// Validates each group in turn and reports the first problem. WriterConfig needs no check:
  /// any value of its fields is usable. Whether this platform can write the format is a
  /// separate question; AudioRecorder::enableFileOutput asks both.
  [[nodiscard]] Result<NoneType, std::string> validate() const;

  static std::shared_ptr<AudioFileProperties> CreateFromJSIValue(
      facebook::jsi::Runtime &runtime,
      const facebook::jsi::Value &value);

  PathConfig path;
  AudioLayout fileLayout;
  EncodingConfig encoding;
  WriterConfig writer;
};

} // namespace audioapi
