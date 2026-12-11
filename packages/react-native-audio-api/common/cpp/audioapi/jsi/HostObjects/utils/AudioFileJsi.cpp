#include <audioapi/jsi/HostObjects/utils/AudioFileJsi.h>

#include <audioapi/jsi/JsiUtils.h>
#include <audioapi/utils/AudioLayout.h>

#include <jsi/jsi.h>

#include <cstddef>
#include <memory>
#include <string>
#include <utility>

namespace jsi = facebook::jsi;

namespace audioapi::option_parser {

using jsiutils::isAbsent;
using FileDirectory = AudioFileProperties::FileDirectory;
using FileFormat = AudioFileProperties::FileFormat;
using BitDepth = AudioFileProperties::BitDepth;
using IOSAudioQuality = AudioFileProperties::IOSAudioQuality;

Result<AudioRecorderOptions, std::string> parseAudioRecorderOptions(
    jsi::Runtime &runtime,
    const jsi::Value &value) {
  AudioRecorderOptions options;

  if (isAbsent(value)) {
    return Ok(options);
  }
  if (!value.isObject()) {
    return Err(std::string("createAudioRecorder options must be an object."));
  }

  auto jsOptions = value.getObject(runtime);

  auto androidInputPreset = jsOptions.getProperty(runtime, "androidInputPreset");
  if (!isAbsent(androidInputPreset)) {
    if (!androidInputPreset.isString()) {
      return Err(std::string("androidInputPreset must be a string."));
    }
    auto presetResult = AudioRecorderOptions::parseAndroidInputPreset(
        androidInputPreset.getString(runtime).utf8(runtime));
    if (presetResult.is_err()) {
      return Err(presetResult.unwrap_err());
    }
    options.androidInputPreset = presetResult.unwrap();
  }

  auto iosVoiceProcessing = jsOptions.getProperty(runtime, "iosVoiceProcessing");
  if (!isAbsent(iosVoiceProcessing)) {
    if (!iosVoiceProcessing.isBool()) {
      return Err(std::string("iosVoiceProcessing must be a boolean."));
    }
    options.iosVoiceProcessing = iosVoiceProcessing.getBool();
  }

  return Ok(options);
}

std::shared_ptr<AudioFileProperties> parseAudioFileProperties(
    jsi::Runtime &runtime,
    const jsi::Value &value) {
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
      AudioFileProperties::PathConfig{
          .directory = directory,
          .subDirectory = std::move(subDirectory),
          .fileName = std::move(fileName),
      },
      AudioLayout{
          .sampleRate = sampleRate,
          .channelCount = channelCount,
      },
      AudioFileProperties::EncodingConfig{
          .format = format,
          .bitRate = bitRate,
          .bitDepth = bitDepth,
          .flacCompressionLevel = flacCompressionLevel,
          .iosAudioQuality = iosAudioQuality,
      },
      AudioFileProperties::WriterConfig{
          .rotateIntervalBytes = rotateIntervalBytes,
          .androidFlushIntervalMs = androidFlushIntervalMs,
      });
}

} // namespace audioapi::option_parser

namespace audioapi {

using jsiutils::makeObject;
using jsiutils::toJsiValue;

jsi::Object toJsiObject(jsi::Runtime &runtime, const FileInfo &info) {
  auto paths = jsi::Array(runtime, info.paths.size());
  for (size_t i = 0; i < info.paths.size(); ++i) {
    paths.setValueAtIndex(runtime, i, toJsiValue(runtime, info.paths[i]));
  }

  auto fileInfo = makeObject(
      runtime, {{"paths", std::move(paths)}, {"size", info.size}, {"duration", info.duration}});

  if (!info.incompleteFiles.empty()) {
    auto incompleteFiles = jsi::Array(runtime, info.incompleteFiles.size());
    for (size_t i = 0; i < info.incompleteFiles.size(); ++i) {
      const auto &file = info.incompleteFiles[i];
      incompleteFiles.setValueAtIndex(
          runtime,
          i,
          makeObject(
              runtime,
              {{"path", toJsiValue(runtime, file.path)},
               {"error", toJsiValue(runtime, file.error)}}));
    }
    fileInfo.setProperty(runtime, "incompleteFiles", incompleteFiles);
  }
  return fileInfo;
}

jsi::Object toJsiObject(jsi::Runtime &runtime, const EncodedFileInfo &info) {
  return makeObject(
      runtime,
      {{"path", toJsiValue(runtime, info.path)}, {"size", info.size}, {"duration", info.duration}});
}

} // namespace audioapi
