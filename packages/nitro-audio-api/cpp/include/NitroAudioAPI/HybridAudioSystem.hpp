#pragma once

#include <NitroAudioAPI/HybridAudioSystemSpec.hpp>

#include <optional>
#include <string>
#include <unordered_map>
#include <variant>

namespace margelo::nitro::nitroaudioapi {

/// iOS `AudioSystem` (`apple/HybridAudioSystem.mm`): forwards to the managers of the current
/// `AudioAPIHost`, as React Native's `AudioAPIModule.mm` does. Android implements the spec in
/// Kotlin.
class HybridAudioSystem final : public HybridAudioSystemSpec {
 public:
  double getDevicePreferredSampleRate() override;
  bool isFfmpegEnabled() override;

  Promise<void> setAudioSessionActivity(bool enabled) override;
  void setSystemOptions(const IOSSessionOptions &ios, const AndroidSessionOptions &android)
      override;
  void disableSessionManagement() override;

  void observeAudioInterruptions(AudioFocusType focusType, bool enabled) override;
  void activelyReclaimSession(bool enabled) override;
  void observeVolumeChanges(bool enabled) override;
  double getSystemVolume() override;

  Promise<PermissionStatus> requestRecordingPermissions() override;
  Promise<PermissionStatus> checkRecordingPermissions() override;
  Promise<PermissionStatus> requestNotificationPermissions() override;
  Promise<PermissionStatus> checkNotificationPermissions() override;

  Promise<AudioDevicesInfo> getDevicesInfo() override;
  Promise<void> setInputDevice(const std::optional<std::string> &deviceId) override;
  Promise<void> setCommunicationDevice(const std::string &device) override;
  Promise<std::optional<AudioDeviceInfo>> getCommunicationDevice() override;

  Promise<NotificationOpResponse> showNotification(
      NotificationType type,
      const std::string &key,
      const std::unordered_map<std::string, std::variant<bool, std::string, double>> &options)
      override;
  Promise<NotificationOpResponse> hideNotification(const std::string &key) override;
  Promise<bool> isNotificationActive(const std::string &key) override;
};

} // namespace margelo::nitro::nitroaudioapi
