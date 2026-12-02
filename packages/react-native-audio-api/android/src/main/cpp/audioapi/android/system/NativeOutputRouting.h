#pragma once

#include <fbjni/fbjni.h>
#include <oboe/Oboe.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace audioapi {

using namespace facebook;

class AndroidAudioPlayer;

/// @brief The output device media players open on; the Kotlin BluetoothScoLink decides when it
/// is set.
///
/// Every media player opens its stream on the pinned device (kSystemDefaultDeviceId leaves it to
/// the platform), and a pin change reopens the live ones. Voice-communication players are not
/// pinned: they already follow the communication device.
class NativeOutputRouting : public jni::JavaClass<NativeOutputRouting> {
 public:
  static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/system/NativeOutputRouting;";

  /// Leaves the output device to the platform, which is Oboe's default.
  static constexpr int32_t kSystemDefaultDeviceId = oboe::kUnspecified;

  static void registerNatives();

  /// @brief The device media streams open on; kSystemDefaultDeviceId lets the platform pick.
  static int32_t pinnedOutputDevice();

  /// @brief Lists a player for followPinnedOutputDevice once its context is bound; it drops off
  /// once destroyed.
  static void registerPlayer(const std::shared_ptr<AndroidAudioPlayer> &player);

 private:
  static std::atomic<int32_t> pinnedOutputDevice_;
  static std::mutex playersMutex_;
  /// Guarded by playersMutex_, which is never held while a player's own locks are taken.
  static std::vector<std::weak_ptr<AndroidAudioPlayer>> players_;

  static void storePinnedOutputDevice(jni::alias_ref<jni::JClass>, jint deviceId);

  /// @brief Reopens each live player whose stream is not on the current pin. Blocking.
  static void followPinnedOutputDevice(jni::alias_ref<jni::JClass>);

  static void pruneExpiredPlayersLocked();
};

} // namespace audioapi
