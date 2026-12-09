#pragma once

#include <array>
#include <concepts>
#include <cstdint>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

/// The values `AudioSystem` takes and returns, mirroring `src/system/types.ts`.
namespace audioapi {

struct AudioDeviceInfo {
  std::string id;
  std::string name;
  std::string category;
};

struct AudioDevicesInfo {
  std::vector<AudioDeviceInfo> availableInputs;
  std::vector<AudioDeviceInfo> availableOutputs;
  std::vector<AudioDeviceInfo> currentInputs;
  std::vector<AudioDeviceInfo> currentOutputs;
};

/// The JS names of a system enum's values, as `src/system/types.ts` spells them: each
/// specialization lists them as `values`, a range of `JsName<Enum>`.
template <typename Enum>
struct JsNames;

template <typename Enum>
using JsName = std::pair<Enum, std::string_view>;

/// An enum whose `JsNames` specialization lists its values.
template <typename Enum>
concept NamedInJs =
    std::same_as<std::ranges::range_value_t<decltype(JsNames<Enum>::values)>, JsName<Enum>>;

enum class IOSCategory : uint8_t {
  Ambient,
  MultiRoute,
  PlayAndRecord,
  Playback,
  Record,
  SoloAmbient
};

template <>
struct JsNames<IOSCategory> {
  using enum IOSCategory;
  static constexpr auto values = std::to_array<JsName<IOSCategory>>({
      {Ambient, "ambient"},
      {MultiRoute, "multiRoute"},
      {PlayAndRecord, "playAndRecord"},
      {Playback, "playback"},
      {Record, "record"},
      {SoloAmbient, "soloAmbient"},
  });
};

enum class IOSMode : uint8_t {
  Default,
  DualRoute,
  GameChat,
  Measurement,
  MoviePlayback,
  ShortFormVideo,
  SpokenAudio,
  VideoChat,
  VideoRecording,
  VoiceChat,
  VoicePrompt,
};

template <>
struct JsNames<IOSMode> {
  using enum IOSMode;
  static constexpr auto values = std::to_array<JsName<IOSMode>>({
      {Default, "default"},
      {DualRoute, "dualRoute"},
      {GameChat, "gameChat"},
      {Measurement, "measurement"},
      {MoviePlayback, "moviePlayback"},
      {ShortFormVideo, "shortFormVideo"},
      {SpokenAudio, "spokenAudio"},
      {VideoChat, "videoChat"},
      {VideoRecording, "videoRecording"},
      {VoiceChat, "voiceChat"},
      {VoicePrompt, "voicePrompt"},
  });
};

enum class IOSOption : uint8_t {
  AllowAirPlay,
  AllowBluetoothA2DP,
  AllowBluetoothHFP,
  BluetoothHighQualityRecording,
  DefaultToSpeaker,
  DuckOthers,
  FarFieldInput,
  InterruptSpokenAudioAndMixWithOthers,
  MixWithOthers,
  OverrideMutedMicrophoneInterruption,
};

template <>
struct JsNames<IOSOption> {
  using enum IOSOption;
  static constexpr auto values = std::to_array<JsName<IOSOption>>({
      {AllowAirPlay, "allowAirPlay"},
      {AllowBluetoothA2DP, "allowBluetoothA2DP"},
      {AllowBluetoothHFP, "allowBluetoothHFP"},
      {BluetoothHighQualityRecording, "bluetoothHighQualityRecording"},
      {DefaultToSpeaker, "defaultToSpeaker"},
      {DuckOthers, "duckOthers"},
      {FarFieldInput, "farFieldInput"},
      {InterruptSpokenAudioAndMixWithOthers, "interruptSpokenAudioAndMixWithOthers"},
      {MixWithOthers, "mixWithOthers"},
      {OverrideMutedMicrophoneInterruption, "overrideMutedMicrophoneInterruption"},
  });
};

/// The Android audio focus to request.
enum class AudioFocusType : uint8_t {
  Gain,
  GainTransient,
  GainTransientExclusive,
  GainTransientMayDuck
};

template <>
struct JsNames<AudioFocusType> {
  using enum AudioFocusType;
  static constexpr auto values = std::to_array<JsName<AudioFocusType>>({
      {Gain, "gain"},
      {GainTransient, "gainTransient"},
      {GainTransientExclusive, "gainTransientExclusive"},
      {GainTransientMayDuck, "gainTransientMayDuck"},
  });
};

enum class AndroidAudioMode : uint8_t { InCommunication };

template <>
struct JsNames<AndroidAudioMode> {
  static constexpr auto values = std::to_array<JsName<AndroidAudioMode>>(
      {{AndroidAudioMode::InCommunication, "inCommunication"}});
};

/// The Android communication device to request.
enum class CommunicationDevice : uint8_t { Speaker, Earpiece, SystemDefault };

template <>
struct JsNames<CommunicationDevice> {
  using enum CommunicationDevice;
  static constexpr auto values = std::to_array<JsName<CommunicationDevice>>(
      {{Speaker, "speaker"}, {Earpiece, "earpiece"}, {SystemDefault, "systemDefault"}});
};

enum class NotificationType : uint8_t { Playback, Recording, Simple };

template <>
struct JsNames<NotificationType> {
  using enum NotificationType;
  static constexpr auto values = std::to_array<JsName<NotificationType>>(
      {{Playback, "playback"}, {Recording, "recording"}, {Simple, "simple"}});
};

/// `AVAudioSession` settings; Android ignores them.
struct IOSSessionOptions {
  /// nullopt leaves the session without a category, as JS passing none always has.
  std::optional<IOSCategory> category;
  std::optional<IOSMode> mode;
  std::vector<IOSOption> options;
  bool allowHaptics = false;
  bool notifyOthersOnDeactivation = true;
};

/// Android's audio mode settings; iOS ignores them.
struct AndroidSessionOptions {
  std::optional<AndroidAudioMode> mode;
  std::optional<CommunicationDevice> communicationDevice;
};

/// A JS notification option: a scalar, or an object of strings such as an artwork `{ uri }`.
using NotificationValue =
    std::variant<bool, double, std::string, std::unordered_map<std::string, std::string>>;
using NotificationOptions = std::unordered_map<std::string, NotificationValue>;

/// @return nullopt when @p name is not one of `Enum`'s JS names.
template <NamedInJs Enum>
std::optional<Enum> fromJsName(std::string_view name) {
  for (const auto &[value, jsName] : JsNames<Enum>::values) {
    if (jsName == name) {
      return value;
    }
  }
  return std::nullopt;
}

template <NamedInJs Enum>
std::string_view toJsName(Enum value) {
  for (const auto &[candidate, jsName] : JsNames<Enum>::values) {
    if (candidate == value) {
      return jsName;
    }
  }
  return {};
}

} // namespace audioapi
