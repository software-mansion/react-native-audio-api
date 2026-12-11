#pragma once

/**
 * Stable C++ compatibility API for react-native-audio-api: the engine, with no JSI.
 *
 * Extension packages must include **only** this header, or `audioapi/jsi/StableAPI.h` for code
 * that talks to JS — do not include other `audioapi/...` headers directly. Symbols not reachable
 * through these files are internal and may change without notice.
 */

#include <audioapi/core/AudioConsumer.h>
#include <audioapi/core/AudioNode.h>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/sources/AudioScheduledSourceNode.h>
#include <audioapi/core/utils/Constants.h>
#include <audioapi/core/utils/RenderQuantum.h>
#include <audioapi/dsp/SpectrumAnalyser.h>
#include <audioapi/types/NodeOptions.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/CircularArray.hpp>
#include <audioapi/utils/Macros.h>
