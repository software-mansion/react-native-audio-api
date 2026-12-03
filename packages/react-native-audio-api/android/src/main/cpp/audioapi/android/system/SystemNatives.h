#pragma once

namespace audioapi {

/// @brief Registers the JNI natives of the host-independent Kotlin system objects
/// (`NativeAudioEvents`, `NativeRecorderControl`, `NativeInputRouting`) with the library that
/// contains them. Each host calls it once its library is loaded: React Native from `JNI_OnLoad`,
/// nitro-ui when it installs the audio API.
void registerSystemNatives();

} // namespace audioapi
