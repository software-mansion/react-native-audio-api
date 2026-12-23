#pragma once

/**
 * Stable C++ compatibility API for react-native-audio-api: the JSI layer, on top of the engine
 * exported by `audioapi/compatibility/StableAPI.h`.
 *
 * Include this header from extension code that talks to JS (HostObjects, installers, JS views of
 * audio data); engine-only code includes `audioapi/compatibility/StableAPI.h`.
 */

#include <audioapi/compatibility/StableAPI.h>
#include <audioapi/jsi/audiodata/AudioArrayView.h>
#include <audioapi/jsi/core/AudioNodeHostObject.h>
#include <audioapi/jsi/core/BaseAudioContextHostObject.h>
#include <audioapi/jsi/core/TypedAudioNodePtr.hpp>
#include <audioapi/jsi/core/inputs/AudioConsumerHostObject.h>
#include <audioapi/jsi/core/sources/AudioScheduledSourceNodeHostObject.h>
