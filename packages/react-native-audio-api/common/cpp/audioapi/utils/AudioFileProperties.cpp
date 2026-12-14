#include <audioapi/utils/AudioFileProperties.h>

#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/RecordingFileName.h>
#include <audioapi/encoding/utils/AdtsHeader.h>
#include <audioapi/jsi/HostObject.h>
#include <jsi/jsi.h>
#include <memory>
#include <string>
#include <utility>

namespace audioapi {

AudioFileProperties::AudioFileProperties(
    PathConfig path,
    AudioLayout fileLayout,
    EncodingConfig encoding,
    WriterConfig writer)
    : path(std::move(path)), fileLayout(fileLayout), encoding(encoding), writer(writer) {}

namespace {

constexpr int MAX_FLAC_COMPRESSION_LEVEL = 8;
/// 7.1, the widest layout the codecs define a channel order for. Opus could go on to 255 channels
/// with mapping family 255, which opusfile, and so this library's own decoder, refuses to play.
constexpr int MAX_CODEC_CHANNEL_COUNT = 8;

/// The JS layer passes enums as plain numbers, so any value can arrive in one.
template <typename Enum>
bool isWithin(Enum value, Enum last) {
  return static_cast<std::uint8_t>(value) <= static_cast<std::uint8_t>(last);
}

/// A sample rate in (0, MAX_FILE_SAMPLE_RATE], and between 1 and the format's maxChannelCount
/// channels.
Result<NoneType, std::string> validateFileLayout(
    const AudioLayout &fileLayout,
    AudioFileProperties::FileFormat format) {
  if (!(fileLayout.sampleRate > 0)) {
    return Err("sampleRate must be greater than 0.");
  }
  if (fileLayout.sampleRate > AudioFileProperties::MAX_FILE_SAMPLE_RATE) {
    return Err(
        "sampleRate must be at most 48000 Hz; the system encoders accept no higher rate, got " +
        std::to_string(static_cast<int>(fileLayout.sampleRate)) + ".");
  }
  const int maxChannelCount = AudioFileProperties::maxChannelCount(format);
  if (fileLayout.channelCount <= 0 || fileLayout.channelCount > maxChannelCount) {
    return Err(
        "channelCount must be between 1 and " + std::to_string(maxChannelCount) +
        " for this format, got " + std::to_string(fileLayout.channelCount) + ".");
  }
  return Ok(None);
}

} // namespace

int AudioFileProperties::maxChannelCount(FileFormat format) {
  switch (format) {
    case FileFormat::WAV:
    case FileFormat::CAF:
    case FileFormat::AIFF:
    case FileFormat::ULAW:
    case FileFormat::ALAW:
      return MAX_CHANNEL_COUNT;
    case FileFormat::ADTS:
      return adts::MAX_CHANNEL_CONFIGURATION;
    case FileFormat::M4A:
    case FileFormat::FLAC:
    case FileFormat::ALAC:
    case FileFormat::OPUS_OGG:
    case FileFormat::OPUS_WEBM:
    case FileFormat::VORBIS_WEBM:
      return MAX_CODEC_CHANNEL_COUNT;
  }
  return MAX_CODEC_CHANNEL_COUNT;
}

Result<NoneType, std::string> AudioFileProperties::PathConfig::validate() const {
  auto fileNameResult = recording_file_name::validateFileName(fileName);
  if (fileNameResult.is_err()) {
    return fileNameResult;
  }
  if (!isWithin(directory, FileDirectory::Cache)) {
    return Err("directory is not a FileDirectory value.");
  }
  return Ok(None);
}

Result<NoneType, std::string> AudioFileProperties::EncodingConfig::validate() const {
  if (!isWithin(format, FileFormat::ALAW)) {
    return Err("format is not a FileFormat value.");
  }
  if (!isWithin(bitDepth, BitDepth::Bit32)) {
    return Err("bitDepth is not a BitDepth value.");
  }
  if (!isWithin(iosAudioQuality, IOSAudioQuality::Max)) {
    return Err("iosQuality is not an IOSAudioQuality value.");
  }
  if (flacCompressionLevel < 0 || flacCompressionLevel > MAX_FLAC_COMPRESSION_LEVEL) {
    return Err(
        "flacCompressionLevel must be between 0 and " + std::to_string(MAX_FLAC_COMPRESSION_LEVEL) +
        ".");
  }
  return Ok(None);
}

Result<NoneType, std::string> AudioFileProperties::validate() const {
  // The channel limit depends on the format, so the encoding is checked first.
  return path.validate()
      .and_then([this](NoneType) { return encoding.validate(); })
      .and_then([this](NoneType) { return validateFileLayout(fileLayout, encoding.format); });
}

std::shared_ptr<AudioFileProperties> AudioFileProperties::CreateFromJSIValue(
    facebook::jsi::Runtime &runtime,
    const facebook::jsi::Value &value) {
  auto options = value.asObject(runtime);

  FileDirectory directory =
      static_cast<FileDirectory>(options.getProperty(runtime, "directory").asNumber());

  std::string subDirectory =
      options.getProperty(runtime, "subDirectory").asString(runtime).utf8(runtime);

  std::string fileName = options.getProperty(runtime, "fileName").asString(runtime).utf8(runtime);

  int channelCount = static_cast<int>(options.getProperty(runtime, "channelCount").asNumber());

  // Recording-only fields: encodeAudioData leaves them out.
  auto rotateIntervalValue = options.getProperty(runtime, "rotateIntervalBytes");
  size_t rotateIntervalBytes =
      rotateIntervalValue.isNumber() ? static_cast<size_t>(rotateIntervalValue.getNumber()) : 0;

  FileFormat format = static_cast<FileFormat>(options.getProperty(runtime, "format").asNumber());

  auto androidFlushIntervalValue = options.getProperty(runtime, "androidFlushIntervalMs");
  int androidFlushIntervalMs = androidFlushIntervalValue.isNumber()
      ? static_cast<int>(androidFlushIntervalValue.getNumber())
      : 0;

  auto presetOptions = options.getProperty(runtime, "preset").asObject(runtime);

  float sampleRate =
      static_cast<float>(presetOptions.getProperty(runtime, "sampleRate").asNumber());

  size_t bitRate = static_cast<size_t>(presetOptions.getProperty(runtime, "bitRate").asNumber());

  BitDepth bitDepth =
      static_cast<BitDepth>(presetOptions.getProperty(runtime, "bitDepth").asNumber());

  int flacCompressionLevel =
      static_cast<int>(presetOptions.getProperty(runtime, "flacCompressionLevel").asNumber());

  IOSAudioQuality iosAudioQuality =
      static_cast<IOSAudioQuality>(presetOptions.getProperty(runtime, "iosQuality").asNumber());

  return std::make_shared<AudioFileProperties>(
      PathConfig{
          .directory = directory,
          .subDirectory = std::move(subDirectory),
          .fileName = std::move(fileName),
      },
      AudioLayout{
          .sampleRate = sampleRate,
          .channelCount = channelCount,
      },
      EncodingConfig{
          .format = format,
          .bitRate = bitRate,
          .bitDepth = bitDepth,
          .flacCompressionLevel = flacCompressionLevel,
          .iosAudioQuality = iosAudioQuality,
      },
      WriterConfig{
          .rotateIntervalBytes = rotateIntervalBytes,
          .androidFlushIntervalMs = androidFlushIntervalMs,
      });
}

} // namespace audioapi
