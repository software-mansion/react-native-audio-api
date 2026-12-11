#pragma once

/**
 * Stable C++ compatibility API for react-native-audio-api: the JSI layer, on top of the engine
 * exported by `audioapi/compatibility/StableAPI.h`.
 *
 * Include this header from extension code that talks to JS (HostObjects, installers, JS views of
 * audio data); engine-only code includes `audioapi/compatibility/StableAPI.h`.
 */

#include <audioapi/compatibility/StableAPI.h>
#include <audioapi/jsi/AudioArrayView.h>
#include <audioapi/jsi/HostObjects/AudioConsumerHostObject.h>
#include <audioapi/jsi/HostObjects/AudioNodeHostObject.h>
#include <audioapi/jsi/HostObjects/BaseAudioContextHostObject.h>
#include <audioapi/jsi/HostObjects/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/HostObjects/sources/AudioScheduledSourceNodeHostObject.h>
