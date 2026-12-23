#pragma once

#include <audioapi/android/system/JniAudioEventDispatcher.h>
#include <audioapi/android/system/NativeInputRouting.h>
#include <audioapi/android/system/NativeRecorderControl.h>

namespace audioapi {

/// @brief Registers the native methods of every Kotlin class in `com.swmansion.audioapi.system`.
/// @note The host calls it once, before `AudioSystem.initialize`, on a thread that can find the
/// app's classes: in its `JNI_OnLoad`, or on a thread Java started.
inline void registerSystemNativeMethods() {
  JniAudioEventDispatcher::registerNatives();
  NativeRecorderControl::registerNatives();
  NativeInputRouting::registerNatives();
}

} // namespace audioapi
