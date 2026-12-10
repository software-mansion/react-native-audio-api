#pragma once

#include <audioapi/system/AudioClients.h>
#include <audioapi/system/AudioSystem.h>
#include <fbjni/fbjni.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace audioapi {

using namespace facebook;

/// @brief The Android `AudioSystem`: forwards every call to the Kotlin `AudioSystem` object
/// (`system/AudioSystem.kt`), which its constructor attaches the runtime's components to, while
/// its runtime's lease is current: every call holds `lockIfCurrent()`, and without it does nothing
/// (results fail, getters return 0).
///
/// Each call attaches its thread to the JVM with the app's class loader for its duration, so it may
/// come from a native thread. Kotlin's system events come back through the static native
/// `AudioSystem.broadcastEvent` (Kotlin) to `AudioClients::shared()`.
class AndroidAudioSystem final : public AudioSystem {
 public:
  /// Kotlin `system/AudioSystem`.
  struct JAudioSystem : jni::JavaClass<JAudioSystem> {
    static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/system/AudioSystem;";
  };

  /// `android.content.Context`
  struct JContext : jni::JavaClass<JContext> {
    static auto constexpr kJavaDescriptor = "Landroid/content/Context;";
  };

  /// Kotlin `system/notification/ArtworkLoader`.
  struct JArtworkLoader : jni::JavaClass<JArtworkLoader> {
    static auto constexpr kJavaDescriptor =
        "Lcom/swmansion/audioapi/system/notification/ArtworkLoader;";
  };

  /// @param lease the runtime's, already attached.
  /// @param applicationContext and @p artworkLoader are what the runtime's components are built over.
  AndroidAudioSystem(
      std::shared_ptr<AudioClientLease> lease,
      const jni::alias_ref<JContext::javaobject> &applicationContext,
      const jni::alias_ref<JArtworkLoader::javaobject> &artworkLoader);

  /// @brief Returns the Kotlin `AudioSystem` to idle (`cleanup()`): the platform's cleanup.
  static void cleanup();

  /// @brief Registers `AudioSystem.broadcastEvent` (Kotlin).
  static void registerNatives();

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
  /// `AudioSystem.broadcastEvent` (Kotlin): hands the event to `AudioClients::shared()`.
  static void broadcastEvent(
      jni::alias_ref<jni::JClass> /*clazz*/,
      jint eventOrdinal,
      const jni::alias_ref<jni::JMap<jstring, jobject>> &eventBody);

  /// Runs @p call (see `callJava`) under `lockIfCurrent()`.
  template <typename T, typename Call>
  SystemResult<T> callKotlin(Call &&call);

  const std::shared_ptr<AudioClientLease> lease_;
};

} // namespace audioapi
