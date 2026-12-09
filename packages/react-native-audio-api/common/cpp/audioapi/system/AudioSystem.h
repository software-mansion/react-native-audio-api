#pragma once

#include <audioapi/system/SystemError.h>
#include <audioapi/system/SystemTypes.h>
#include <audioapi/utils/Macros.h>

#include <optional>
#include <string>

namespace audioapi {

/// @brief The platform's audio session, devices and notifications, as `AudioManagerHostObject`
/// exposes them to JS. Permissions are not here: the host framework's module asks for them.
///
/// Calls come one at a time from a worker thread, never the main or the JS thread, and return
/// once done: an implementation hops to the threads its platform needs and waits there. A setter
/// that does not apply to a platform is accepted and ignored there.
class AudioSystem {
 public:
  AudioSystem() = default;
  virtual ~AudioSystem() = default;
  DELETE_COPY_AND_MOVE(AudioSystem);

  /// @brief Called by the host when its JS runtime goes away: drops the platform components, so
  /// later calls fail or do nothing and no further event reaches the registry. Any thread.
  virtual void invalidate() = 0;

  /// Called on the JS thread.
  [[nodiscard]] virtual double devicePreferredSampleRate() = 0;
  /// The output volume, 0 to 1, on the scale of the `volumeChange` event. Called on the JS thread.
  [[nodiscard]] virtual double systemVolume() = 0;

  virtual SystemResult<NoneType> setAudioSessionActivity(bool enabled) = 0;
  virtual void setSystemOptions(
      const IOSSessionOptions &ios,
      const AndroidSessionOptions &android) = 0;
  virtual void disableSessionManagement() = 0;

  virtual void observeAudioInterruptions(AudioFocusType focusType, bool enabled) = 0;
  virtual void activelyReclaimSession(bool enabled) = 0;
  virtual void observeVolumeChanges(bool enabled) = 0;

  virtual SystemResult<AudioDevicesInfo> getDevicesInfo() = 0;
  /// @param deviceId nullopt drops the selection, so the system chooses the input again.
  virtual SystemResult<NoneType> setInputDevice(const std::optional<std::string> &deviceId) = 0;
  virtual SystemResult<NoneType> setCommunicationDevice(CommunicationDevice device) = 0;
  virtual SystemResult<std::optional<AudioDeviceInfo>> getCommunicationDevice() = 0;

  virtual SystemResult<NoneType> showNotification(
      NotificationType type,
      const std::string &key,
      const NotificationOptions &options) = 0;
  virtual SystemResult<NoneType> hideNotification(const std::string &key) = 0;
  virtual SystemResult<bool> isNotificationActive(const std::string &key) = 0;
};

} // namespace audioapi
