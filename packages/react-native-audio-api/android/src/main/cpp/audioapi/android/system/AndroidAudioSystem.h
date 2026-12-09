#pragma once

#include <audioapi/events/IAudioEventHandlerRegistry.h>
#include <audioapi/system/AudioSystem.h>
#include <fbjni/fbjni.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace audioapi {

using namespace facebook;

/// @brief The Android `AudioSystem`: forwards every call to the Kotlin `AudioSystem` object, which
/// reaches the library's Android system components.
///
/// Each call attaches its thread to the JVM with the app's class loader for its duration, so it may
/// come from a native thread.
///
/// Kotlin's system events come back through the static native `AudioSystem.broadcastEvent`
/// (Kotlin). Kotlin's `AudioSystem` is process-wide, so they reach one instance: the newest, until
/// it is invalidated. Events while none is live are dropped.
class AndroidAudioSystem final : public AudioSystem {
 public:
  explicit AndroidAudioSystem(std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry);
  ~AndroidAudioSystem() override;

  /// @brief Registers `AudioSystem.broadcastEvent` (Kotlin).
  static void registerNatives();

  /// @brief If this is still the live instance: stops sending Kotlin's events to its registry (once
  /// it returns, none is on its way there) and releases the Kotlin `AudioSystem`'s components
  /// (`AudioSystem.cleanup()`). A newer instance is left as it is. Every later call fails.
  /// Idempotent.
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
  /// The newest live instance's registry. Guarded by `currentRegistryMutex_`.
  inline static std::shared_ptr<IAudioEventHandlerRegistry> currentRegistry_;
  inline static std::mutex currentRegistryMutex_;

  std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry_;
  std::atomic<bool> invalidated_{false};

  /// `AudioSystem.broadcastEvent` (Kotlin): hands the event to `currentRegistry_`, or drops it.
  static void broadcastEvent(
      jni::alias_ref<jni::JClass> /*clazz*/,
      jint eventOrdinal,
      const jni::alias_ref<jni::JMap<jstring, jobject>> &eventBody);

  /// Runs @p call on the Kotlin `AudioSystem` (see `callJava`), or fails once invalidated.
  template <typename T, typename Call>
  SystemResult<T> callKotlin(Call &&call);
};

} // namespace audioapi
