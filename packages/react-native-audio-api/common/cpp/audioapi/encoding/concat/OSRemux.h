#pragma once

#include <audioapi/utils/Result.hpp>

#include <string>
#include <vector>

#if defined(__ANDROID__)
#include <audioapi/android/encoding/concat/AndroidRemux.h>
#define RN_AUDIO_API_HAS_OS_REMUX 1
#elif defined(__APPLE__) && !defined(RN_AUDIO_API_TEST) && !defined(RN_AUDIO_API_NODE)
#include <audioapi/ios/encoding/concat/IOSRemux.h>
#define RN_AUDIO_API_HAS_OS_REMUX 1
#else
#define RN_AUDIO_API_HAS_OS_REMUX 0
#endif

namespace audioapi::encoding {

using AudioRemuxResult = Result<std::string, std::string>;

inline AudioRemuxResult remuxConcatAudioFiles(
    const std::vector<std::string> &inputPaths,
    const std::string &outputPath) {
#if defined(__ANDROID__)
  return android::encoding::concatAudioFiles(inputPaths, outputPath);
#elif defined(__APPLE__) && !defined(RN_AUDIO_API_TEST) && !defined(RN_AUDIO_API_NODE)
  return ios::encoding::concatAudioFiles(inputPaths, outputPath);
#else
  (void)inputPaths;
  (void)outputPath;
  return Err("concatAudioFiles remux requires iOS or Android.");
#endif
}

} // namespace audioapi::encoding
