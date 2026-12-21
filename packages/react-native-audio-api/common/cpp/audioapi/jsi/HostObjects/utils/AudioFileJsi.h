#pragma once

#include <audioapi/core/inputs/FileInfo.h>
#include <audioapi/utils/AudioFileProperties.h>
#include <audioapi/utils/AudioRecorderOptions.h>
#include <audioapi/utils/Result.hpp>

#include <jsi/jsi.h>

#include <memory>
#include <string>

/// The JS side of recording and encoding to files: the options JS passes in, and the file
/// infos it gets back.

namespace audioapi::option_parser {

/// Reads the options out of the object passed to `createAudioRecorder`. An absent options
/// object or property keeps its default; a property of the wrong type, or a preset name
/// that is not an AndroidInputPreset, is an error rather than being silently ignored.
Result<AudioRecorderOptions, std::string> parseAudioRecorderOptions(
    facebook::jsi::Runtime &runtime,
    const facebook::jsi::Value &value);

/// Reads the file properties that `AudioRecorder.enableFileOutput` and `encodeAudioData` take.
/// Values are not checked here: `AudioFileProperties::validate` does that.
std::shared_ptr<AudioFileProperties> parseAudioFileProperties(
    facebook::jsi::Runtime &runtime,
    const facebook::jsi::Value &value);

} // namespace audioapi::option_parser

namespace audioapi {

/// The JS `FileInfo` that `AudioRecorder.stop()` and `consumeLastRecordingResult()` return.
facebook::jsi::Object toJsiObject(facebook::jsi::Runtime &runtime, const FileInfo &info);

/// The JS `EncodedFileInfo` that `encodeAudioData` returns.
facebook::jsi::Object toJsiObject(facebook::jsi::Runtime &runtime, const EncodedFileInfo &info);

} // namespace audioapi
