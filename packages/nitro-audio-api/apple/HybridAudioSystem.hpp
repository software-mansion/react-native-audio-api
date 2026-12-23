#pragma once

#include <NitroAudioAPI/HybridAudioSystemSpec.hpp>

#include <optional>
#include <string>
#include <unordered_map>
#include <variant>

namespace margelo::nitro::nitroaudioapi {

class HybridAudioSystem final : public HybridAudioSystemSpec {
 public:
  double getDevicePreferredSampleRate() override;
  bool isFfmpegEnabled() override;

  Promise<void> setAudioSessionActivity(bool enabled) override;
  void setSystemOptions(const IOSSessionOptions &ios, const AndroidSessionOptions &android)
      override;
  void disableSessionManagement() override;

  void observeAudioInterruptions(const std::string &focusType, bool enabled) override;
  void observeRecordingInterruptions(bool enabled) override;
  bool isRecordingInterrupted() override;
  void activelyReclaimSession(bool enabled) override;
  void observeVolumeChanges(bool enabled) override;
  double getSystemVolume() override;

  Promise<std::string> requestRecordingPermissions() override;
  Promise<std::string> checkRecordingPermissions() override;
  Promise<std::string> requestNotificationPermissions() override;
  Promise<std::string> checkNotificationPermissions() override;

  Promise<AudioDevicesInfo> getDevicesInfo() override;
  Promise<void> setInputDevice(const std::optional<std::string> &deviceId) override;
  Promise<void> setCommunicationDevice(const std::string &device) override;
  Promise<std::optional<AudioDeviceInfo>> getCommunicationDevice() override;

  Promise<void> showNotification(
      const std::string &type,
      const std::string &key,
      const std::unordered_map<std::string, std::variant<bool, std::string, double>> &options)
      override;
  Promise<void> hideNotification(const std::string &key) override;
};

} // namespace margelo::nitro::nitroaudioapi
