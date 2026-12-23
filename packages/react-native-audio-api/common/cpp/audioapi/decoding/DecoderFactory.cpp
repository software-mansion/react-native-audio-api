#include <audioapi/decoding/DecoderFactory.h>
#include <audioapi/decoding/PlatformDecoder.h>
#include <audioapi/decoding/backends/MiniAudioDecoder.h>
#include <audioapi/decoding/backends/RawPcmDecoder.h>

#if RN_AUDIO_API_FFMPEG_ENABLED
#include <audioapi/decoding/backends/FfmpegDecoder.h>
#endif

#include <concepts>
#include <memory>
#include <utility>

namespace audioapi::decoding {
namespace {

// Combines multiple lambdas into one visitor so std::visit can dispatch on DecoderSource
// (each lambda handles a different std::variant alternative).
template <class... Ts>
struct overloaded : Ts... {
  using Ts::operator()...;
};
template <class... Ts>
overloaded(Ts...) -> overloaded<Ts...>;

template <typename Decoder, typename Source>
CreateDecoderResult openWith(std::unique_ptr<Decoder> decoder, const Source &source) {
  return decoder->open(source).inspect_err([&] { decoder->close(); }).map([&] {
    return DecoderPtr(std::move(decoder));
  });
}

template <typename Decoder, typename Source>
CreateDecoderResult createAndOpen(const Source &source) {
  return openWith(std::make_unique<Decoder>(), source);
}

template <typename Source>
CreateDecoderResult openWithPlatformDecoder(const Source &source) {
  auto decoder = createPlatformDecoder();
  if (decoder == nullptr) {
    return Err("No system decoder on this platform");
  }
  return openWith(std::move(decoder), source);
}

template <typename Source>
CreateDecoderResult openWithEitherDecoder(const Source &source, const char *errorMessage) {
  const bool platformFirst = prefersPlatformDecoder();
  if (platformFirst) {
    if (auto result = openWithPlatformDecoder(source); result.is_ok()) {
      return result;
    }
  }
  if (auto result = createAndOpen<miniaudio::MiniAudioDecoder>(source); result.is_ok()) {
    return result;
  }
  if (!platformFirst) {
    if (auto result = openWithPlatformDecoder(source); result.is_ok()) {
      return result;
    }
  }
  return Err(errorMessage);
}

} // namespace

CreateDecoderResult createDecoder(const DecoderSource &source) {
  return std::visit(
      overloaded{
          [](const LocalFileSource &localSource) -> CreateDecoderResult {
            if (localSource.path.empty()) {
              return Err("DecoderFactory: local file path is empty");
            }
            return openWithEitherDecoder(
                localSource, "Cannot open local file: unsupported or invalid audio format");
          },
          [](const EncodedMemorySource &memorySource) -> CreateDecoderResult {
            if (memorySource.data.empty()) {
              return Err("DecoderFactory: encoded memory source is empty");
            }
            return openWithEitherDecoder(
                memorySource, "Cannot decode encoded memory: unsupported or invalid audio format");
          },
          [](const RemoteUrlSource &remoteSource) -> CreateDecoderResult {
            if (remoteSource.url.empty()) {
              return Err("DecoderFactory: remote URL is empty");
            }
#if RN_AUDIO_API_FFMPEG_ENABLED
            return createAndOpen<ffmpeg::FfmpegDecoder>(remoteSource);
#else
            (void)remoteSource;
            return Err("FFmpeg is disabled, cannot decode remote URL");
#endif
          },
          [](const RawPcmSource &pcmSource) -> CreateDecoderResult {
            return createAndOpen<raw_pcm::RawPcmDecoder>(pcmSource);
          },
          [](const RawPcmBase64Source &pcmSource) -> CreateDecoderResult {
            return createAndOpen<raw_pcm::RawPcmDecoder>(pcmSource);
          },
      },
      source);
}

} // namespace audioapi::decoding
