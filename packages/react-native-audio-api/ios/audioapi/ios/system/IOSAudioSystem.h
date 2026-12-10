#pragma once

#include <audioapi/system/AudioClients.h>
#include <audioapi/system/AudioSystem.h>

#include <memory>
#include <optional>
#include <string>

namespace audioapi {

/// @brief The iOS `AudioSystem`: forwards every call to the app's audio singletons
/// (`AudioSessionManager`, `AudioEngine`, `SystemNotificationManager`, `NotificationRegistry`)
/// while its runtime's lease is current: every call holds `lockIfCurrent()`, and without it does
/// nothing (results fail, getters return 0).
class IOSAudioSystem final : public AudioSystem {
 public:
  /// @brief Starts the system observation the engine recovers through.
  /// @param lease the runtime's, already attached.
  explicit IOSAudioSystem(std::shared_ptr<AudioClientLease> lease);

  [[nodiscard]] double devicePreferredSampleRate() override;
  [[nodiscard]] double systemVolume() override;

  SystemResult<NoneType> setAudioSessionActivity(bool enabled) override;
  void setSystemOptions(const IOSSessionOptions &ios, const AndroidSessionOptions &android)
      override;
  void disableSessionManagement() override;

  void observeAudioInterruptions(AudioFocusType focusType, bool enabled) override;
  void activelyReclaimSession(bool enabled) override;
  void observeVolumeChanges(bool enabled) override;

  SystemResult<AudioDevicesInfo> getDevicesInfo() override;
  SystemResult<NoneType> setInputDevice(const std::optional<std::string> &deviceId) override;
  SystemResult<NoneType> setCommunicationDevice(CommunicationDevice device) override;
  SystemResult<std::optional<AudioDeviceInfo>> getCommunicationDevice() override;

  SystemResult<NoneType> showNotification(
      NotificationType type,
      const std::string &key,
      const NotificationOptions &options) override;
  SystemResult<NoneType> hideNotification(const std::string &key) override;
  SystemResult<bool> isNotificationActive(const std::string &key) override;

 private:
  const std::shared_ptr<AudioClientLease> lease_;
};

} // namespace audioapi
