#pragma once

#include <audioapi/events/IAudioEventHandlerRegistry.h>
#include <audioapi/system/AudioSystem.h>
#include <fbjni/fbjni.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

namespace audioapi {

using namespace facebook;

/// @brief The Android `AudioSystem`, one per runtime as `IOSAudioSystem` is: builds its own Kotlin
/// `AudioSystem` (`system/AudioSystem.kt`) and forwards every call to it.
///
/// Each call attaches its thread to the JVM with the app's class loader for its duration, so it may
/// come from a native thread.
///
/// Kotlin's system events come back through the static native `AudioSystem.broadcastEvent`
/// (Kotlin), tagged with this instance's `runtimeId_`, and reach its registry
/// until `invalidate()`.
class AndroidAudioSystem final : public AudioSystem {
 public:
  /// Kotlin `system/AudioSystem`.
  struct JAudioSystem : jni::JavaClass<JAudioSystem> {
    static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/system/AudioSystem;";

    /// Its constructor, whose signature fbjni derives from @p args (`newInstance` is protected).
    template <typename... Args>
    static jni::local_ref<javaobject> create(Args &&...args) {
      return newInstance(std::forward<Args>(args)...);
    }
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

  /// @param applicationContext and @p artworkLoader are what the Kotlin `AudioSystem` is built over.
  AndroidAudioSystem(
      std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry,
      const jni::alias_ref<JContext::javaobject> &applicationContext,
      const jni::alias_ref<JArtworkLoader::javaobject> &artworkLoader);
  ~AndroidAudioSystem() override;

  /// @brief Registers `AudioSystem.broadcastEvent` (Kotlin).
  static void registerNatives();

  /// @brief Stops sending Kotlin's events to this instance's registry (once it returns, none is on
  /// its way there) and releases its Kotlin `AudioSystem` (`cleanup()`); every later call fails.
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
  inline static std::atomic<jint> nextRuntimeId_{0};
  /// Each live instance's registry, by its `runtimeId_`. Guarded by `registriesMutex_`.
  inline static std::unordered_map<jint, std::shared_ptr<IAudioEventHandlerRegistry>> registries_;
  inline static std::mutex registriesMutex_;

  /// Names this instance to its Kotlin `AudioSystem`, whose events carry it to `broadcastEvent`.
  const jint runtimeId_ = ++nextRuntimeId_;
  jni::global_ref<JAudioSystem::javaobject> kotlin_;
  std::atomic<bool> invalidated_{false};

  /// `AudioSystem.broadcastEvent` (Kotlin): hands the event to the registry of @p runtimeId, or
  /// drops it.
  static void broadcastEvent(
      jni::alias_ref<jni::JClass> /*clazz*/,
      jint runtimeId,
      jint eventOrdinal,
      const jni::alias_ref<jni::JMap<jstring, jobject>> &eventBody);

  /// Runs @p call on the Kotlin `AudioSystem` (see `callJava`), or fails once invalidated.
  template <typename T, typename Call>
  SystemResult<T> callKotlin(Call &&call);
};

} // namespace audioapi
