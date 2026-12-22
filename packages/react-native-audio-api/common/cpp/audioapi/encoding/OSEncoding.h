#pragma once

#if defined(__ANDROID__)
#include <audioapi/android/encoding/AndroidEncoder.h>
#define RN_AUDIO_API_HAS_OS_ENCODER 1
namespace audioapi::encoding {
using OsEncoder = android::encoding::AndroidEncoder;
} // namespace audioapi::encoding
#elif defined(__APPLE__) && !defined(RN_AUDIO_API_TEST) && !defined(RN_AUDIO_API_NODE)
#include <audioapi/ios/encoding/IOSEncoder.h>
#define RN_AUDIO_API_HAS_OS_ENCODER 1
namespace audioapi::encoding {
using OsEncoder = ios::encoding::IOSEncoder;
} // namespace audioapi::encoding
#else
#define RN_AUDIO_API_HAS_OS_ENCODER 0
#endif
