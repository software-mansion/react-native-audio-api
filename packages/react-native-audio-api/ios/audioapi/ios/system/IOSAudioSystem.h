#pragma once

#include <audioapi/events/IAudioEventHandlerRegistry.h>
#include <audioapi/system/AudioSystem.h>

#include <memory>
#include <mutex>
#include <optional>
#include <string>

@class AudioEngine;
@class AudioSessionManager;
@class NotificationRegistry;
@class SystemNotificationManager;

namespace audioapi {

/// @brief `AudioSystem` over the iOS platform components it owns: `AudioEngine`,
/// `AudioSessionManager`, `SystemNotificationManager` and `NotificationRegistry`.
///
/// After `invalidate()`, every call that returns a result fails with an error, the other calls do
/// nothing and the synchronous getters return 0.
class IOSAudioSystem final : public AudioSystem {
 public:
  /// @brief Creates the components, which emit their events into `eventRegistry`.
  explicit IOSAudioSystem(std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry);
  /// @brief Takes the components ready-made, e.g. fakes in tests; a nil one makes the calls that
  /// need it fail as after `invalidate()`.
  IOSAudioSystem(
      AudioEngine *audioEngine,
      AudioSessionManager *sessionManager,
      SystemNotificationManager *notificationManager,
      NotificationRegistry *notificationRegistry);

  /// @brief Cleans the components up and drops them.
  ///
  /// A call already running on another thread keeps the components it took and finishes on them.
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
  /// The iOS objects every call goes through, swapped out together by `invalidate()`.
  struct PlatformComponents {
    AudioEngine *audioEngine;
    AudioSessionManager *sessionManager;
    SystemNotificationManager *notificationManager;
    NotificationRegistry *notificationRegistry;
  };

  /// All nil once invalidated.
  PlatformComponents platformComponents_;
  std::mutex platformComponentsMutex_;

  /// @return A copy taken under the mutex: its strong references keep the components alive for
  /// the caller's whole call, even if `invalidate()` runs meanwhile. All nil once invalidated.
  PlatformComponents platformComponentsSnapshot();

  /// @brief Tells the session manager and the engine that the library-managed session went
  /// inactive, on the main thread, and waits for them.
  static void handleSessionDeactivation(const PlatformComponents &platformComponents);
};

} // namespace audioapi
