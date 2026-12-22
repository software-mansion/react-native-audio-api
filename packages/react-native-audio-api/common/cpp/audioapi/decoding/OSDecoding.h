#pragma once

/**
 * Selects the OS-native incremental decoder for the current mobile target.
 *
 *   - Android → AndroidDecoder
 *   - iOS     → IOSDecoder
 *
 * Not available on desktop builds — the C++ unit tests (RN_AUDIO_API_TEST) and the
 * Node.js addon used by the WPT harness (RN_AUDIO_API_NODE) run on macOS but cannot
 * link against the iOS-only sources.
 */

#if defined(__ANDROID__)
#include <audioapi/android/decoding/AndroidDecoder.h>
#define RN_AUDIO_API_HAS_OS_DECODER 1
namespace audioapi::decoding {
using OsDecoder = android::decoding::AndroidDecoder;
} // namespace audioapi::decoding
#elif defined(__APPLE__) && !defined(RN_AUDIO_API_TEST) && !defined(RN_AUDIO_API_NODE)
#include <audioapi/ios/decoding/IOSDecoder.h>
#define RN_AUDIO_API_HAS_OS_DECODER 1
namespace audioapi::decoding {
using OsDecoder = ios::decoding::IOSDecoder;
} // namespace audioapi::decoding
#else
#define RN_AUDIO_API_HAS_OS_DECODER 0
#endif
