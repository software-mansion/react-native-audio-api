#include <audioapi/core/inputs/AudioRecorderOptions.h>

#include <array>
#include <string>
#include <string_view>
#include <utility>

namespace audioapi {

namespace {

using AndroidInputPreset = AudioRecorderOptions::AndroidInputPreset;

constexpr std::array<std::pair<std::string_view, AndroidInputPreset>, 6> ANDROID_INPUT_PRESETS{{
    {"generic", AndroidInputPreset::Generic},
    {"camcorder", AndroidInputPreset::Camcorder},
    {"voiceRecognition", AndroidInputPreset::VoiceRecognition},
    {"voiceCommunication", AndroidInputPreset::VoiceCommunication},
    {"unprocessed", AndroidInputPreset::Unprocessed},
    {"voicePerformance", AndroidInputPreset::VoicePerformance},
}};

} // namespace

Result<AndroidInputPreset, std::string> AudioRecorderOptions::parseAndroidInputPreset(
    const std::string &name) {
  for (const auto &[presetName, preset] : ANDROID_INPUT_PRESETS) {
    if (presetName == name) {
      return Ok(preset);
    }
  }
  return Err("androidInputPreset '" + name + "' is not an AndroidInputPreset.");
}

} // namespace audioapi
