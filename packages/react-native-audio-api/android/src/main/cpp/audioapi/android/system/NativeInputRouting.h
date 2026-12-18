#pragma once

#include <fbjni/fbjni.h>
#include <oboe/Oboe.h>

#include <cstdint>
#include <optional>
#include <string>

namespace audioapi {

using namespace facebook;

/// @brief JNI bridge to the Kotlin AudioInputRouter, which owns the input device
/// selected through AudioManager.setInputDevice and the routing that device needs.
class NativeInputRouting : public jni::JavaClass<NativeInputRouting> {
 public:
  static auto constexpr kJavaDescriptor = "Lcom/swmansion/audioapi/system/NativeInputRouting;";

  /// Leaves the capture device to the platform, which is Oboe's default.
  static constexpr int32_t kSystemDefaultDeviceId = oboe::kUnspecified;

  static void registerNatives();

  /// @brief Announces a capture that is about to open its stream and asks which device
  /// to open it on.
  ///
  /// Every call must be balanced by releaseInputRoute(), including when it returns nullopt.
  /// @returns The device id to open the stream on (kSystemDefaultDeviceId to let the
  /// platform pick), or nullopt when the selected input could not be made to deliver audio.
  static std::optional<int32_t> acquireInputRoute();

  /// @brief Gives back a route from acquireInputRoute(); the last one tears the routing down.
  static void releaseInputRoute();

  /// @brief Tells the router which device the capture stream actually opened on, so
  /// `getDevicesInfo().currentInputs` reports it; kSystemDefaultDeviceId when the platform
  /// does not say.
  static void reportCaptureDevice(int32_t deviceId);

  /// @brief The JS `androidInputPreset` of a running capture whose source outranks @p source
  /// (an Android audio source, which Oboe's input presets share), or nullopt.
  static std::optional<std::string> outrankingCapturePreset(int32_t source);

  /// @brief Called by Kotlin when the input to capture from changed while a recording
  /// may be running; moves the active recorder onto it.
  /// @returns false when the recorder could not continue on the new input.
  static jboolean rerouteActiveCapture(jni::alias_ref<jni::JClass>);
};

} // namespace audioapi
