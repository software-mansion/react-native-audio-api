#pragma once

#include <audioapi/events/IAudioEventHandlerRegistry.h>
#include <audioapi/system/AudioClients.h>
#include <audioapi/system/AudioSystem.h>

#include <memory>
#include <optional>
#include <string>

namespace audioapi {

/// @brief `AudioSystem` for one runtime: its lease on `IOSAudioPlatform`; every call goes to the
/// app's audio singletons, and only while it holds the lease's `lockIfCurrent`.
///
/// Once a newer runtime attached or `invalidate()` ran, every call that returns a result fails with
/// an error, the other calls do nothing and the synchronous getters return 0. A cleanup waits for a
/// call in progress.
class IOSAudioSystem final : public AudioSystem {
 public:
  /// @brief Attaches `eventRegistry` to `IOSAudioPlatform`: the app-wide components' events go to
  /// it until a newer runtime attaches.
  explicit IOSAudioSystem(std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry);

  /// @brief Releases the lease: the components are cleaned up if this runtime is still the
  /// current one.
  void invalidate() override;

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
  const std::unique_ptr<AudioClientLease> lease_;
};

} // namespace audioapi
