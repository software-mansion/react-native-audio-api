#pragma once

/// The logcat tag for `component`: starts every tag the library writes, so its lines can be told
/// apart from the app's and filtered. Mirrors `LogTag.PREFIX` on the Kotlin side.
// A macro so the tag stays one string literal, joined at compile time.
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define RN_AUDIO_API_LOG_TAG(component) "RNAudioAPI." component
