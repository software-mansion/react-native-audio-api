#include <audioapi/decoding/backends/MiniAudioDecoder.h>
#include <audioapi/encoding/utils/AdtsHeader.h>

#include <audioapi/libs/miniaudio/decoders/libopus/miniaudio_libopus.h>
#include <audioapi/libs/miniaudio/decoders/libvorbis/miniaudio_libvorbis.h>
#include <audioapi/libs/miniaudio/miniaudio.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace audioapi::decoding::miniaudio {

namespace {

std::string parseMiniAudioError(ma_result result) {
  const char *description = ma_result_description(result);
  if (description == nullptr) {
    return "Unknown MiniAudio error (" + std::to_string(result) + ")";
  }
  return std::string(description) + " (" + std::to_string(result) + ")";
}

ma_decoder_config makeDecoderConfig(const int outputSampleRate) {
  const ma_uint32 outRate = outputSampleRate > 0 ? static_cast<ma_uint32>(outputSampleRate) : 0;
  ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, outRate);
#if RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED
  config.ppCustomBackendVTables = nullptr;
  config.customBackendCount = 0;
#else
  // NOLINTNEXTLINE(cppcoreguidelines-avoid-c-arrays, modernize-avoid-c-arrays)
  static ma_decoding_backend_vtable *customBackends[] = {
      ma_decoding_backend_libvorbis,
      ma_decoding_backend_libopus,
  };
  // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay)
  config.ppCustomBackendVTables = customBackends;
  config.customBackendCount = sizeof(customBackends) / sizeof(customBackends[0]);
#endif
  return config;
}

/// ADTS shares the MPEG audio sync word and only differs in the layer bits, which MPEG audio
/// reserves. miniaudio's MP3 reader skips the header as junk and resyncs on whatever MPEG-like
/// bytes the AAC data holds, decoding noise, so ADTS is left to the platform decoder.
bool startsWithAdtsHeader(const uint8_t *bytes, size_t size) {
  encoding::adts::HeaderBytes header{};
  if (size < header.size()) {
    return false;
  }
  std::copy_n(bytes, header.size(), header.begin());
  return encoding::adts::parseHeader(header).has_value();
}

bool fileStartsWithAdtsHeader(const std::string &path) {
  encoding::adts::HeaderBytes header{};
  std::ifstream file(path, std::ios::binary);
  file.read(reinterpret_cast<char *>(header.data()), static_cast<std::streamsize>(header.size()));
  return file.gcount() == static_cast<std::streamsize>(header.size()) &&
      startsWithAdtsHeader(header.data(), header.size());
}

/// miniaudio maps a file's channels onto its own default layout for the channel count, and mixes
/// them when the two name different speakers: Vorbis, Opus and FLAC 5.1 carry a back pair, the
/// default 5.1 a side pair. Its channel positions are numbered in WAVE order, so asking for the
/// file's own speakers sorted by position only reorders them into the order every other decoder
/// gives. Nullopt when the default already holds those speakers or the file has no positions.
std::optional<std::vector<ma_channel>> waveOrderedChannelMap(ma_decoder &decoder) {
  std::array<ma_channel, MA_MAX_CHANNELS> fileMap{};
  ma_uint32 channels = 0;
  if (ma_data_source_get_data_format(
          decoder.pBackend, nullptr, &channels, nullptr, fileMap.data(), fileMap.size()) !=
          MA_SUCCESS ||
      channels <= 2) {
    return std::nullopt;
  }
  std::vector<ma_channel> sorted(fileMap.begin(), fileMap.begin() + channels);
  const bool allSpeakers = std::ranges::all_of(sorted, [](ma_channel channel) {
    return channel >= MA_CHANNEL_FRONT_LEFT && channel <= MA_CHANNEL_TOP_BACK_RIGHT;
  });
  std::ranges::sort(sorted);
  if (!allSpeakers || std::ranges::adjacent_find(sorted) != sorted.end()) {
    return std::nullopt;
  }

  std::array<ma_channel, MA_MAX_CHANNELS> defaultMap{};
  ma_channel_map_init_standard(
      ma_standard_channel_map_default, defaultMap.data(), defaultMap.size(), channels);
  if (std::ranges::equal(
          sorted, std::vector<ma_channel>(defaultMap.begin(), defaultMap.begin() + channels))) {
    return std::nullopt;
  }
  return sorted;
}

} // namespace

MiniAudioDecoder::~MiniAudioDecoder() {
  close();
}

void MiniAudioDecoder::teardownDecoder() {
  if (decoder_ != nullptr) {
    ma_decoder_uninit(decoder_.get());
    decoder_.reset();
  }
  memoryCopy_.clear();
  resetOpenMetadata();
}

void MiniAudioDecoder::discardFailedDecoder() {
  decoder_.reset();
  memoryCopy_.clear();
  resetOpenMetadata();
}

void MiniAudioDecoder::close() {
  teardownDecoder();
}

bool MiniAudioDecoder::isOpen() const {
  return decoder_ != nullptr;
}

DecoderResult MiniAudioDecoder::open(const LocalFileSource &source) {
  close();
  if (source.path.empty()) {
    return Err("MiniAudioDecoder::open failed: path is empty");
  }
  if (fileStartsWithAdtsHeader(source.path)) {
    return Err("MiniAudioDecoder::open failed: ADTS AAC is left to the platform decoder");
  }
  return openDecoder(
      [&source](const ma_decoder_config &config, ma_decoder *decoder) {
        return ma_decoder_init_file(source.path.c_str(), &config, decoder);
      },
      source.sampleRate);
}

DecoderResult MiniAudioDecoder::open(const EncodedMemorySource &source) {
  close();
  if (source.data.empty()) {
    return Err("MiniAudioDecoder::open failed: input data is empty");
  }
  if (startsWithAdtsHeader(source.data.data(), source.data.size())) {
    return Err("MiniAudioDecoder::open failed: ADTS AAC is left to the platform decoder");
  }
  memoryCopy_ = source.data;
  return openDecoder(
      [this](const ma_decoder_config &config, ma_decoder *decoder) {
        return ma_decoder_init_memory(memoryCopy_.data(), memoryCopy_.size(), &config, decoder);
      },
      source.sampleRate);
}

DecoderResult MiniAudioDecoder::openDecoder(const InitFunction &init, int sampleRate) {
  ma_decoder_config config = makeDecoderConfig(sampleRate);
  decoder_ = std::make_unique<ma_decoder>();
  ma_result result = init(config, decoder_.get());

  if (result == MA_SUCCESS) {
    if (auto channelMap = waveOrderedChannelMap(*decoder_)) {
      ma_decoder_uninit(decoder_.get());
      config.channels = static_cast<ma_uint32>(channelMap->size());
      config.pChannelMap = channelMap->data();
      result = init(config, decoder_.get());
    }
  }
  if (result != MA_SUCCESS) {
    discardFailedDecoder();
    return Err("MiniAudioDecoder::open failed: " + parseMiniAudioError(result));
  }

  outputChannels_ = static_cast<int>(decoder_->outputChannels);
  outputSampleRate_ = static_cast<int>(decoder_->outputSampleRate);

  ma_uint64 length = 0;
  if (ma_decoder_get_length_in_pcm_frames(decoder_.get(), &length) == MA_SUCCESS) {
    totalPcmFrames_ = static_cast<size_t>(length);
  } else {
    totalPcmFrames_ = 0;
  }
  framePosition_ = 0;
  return Ok(None);
}

size_t MiniAudioDecoder::readPcmFrames(float *outInterleaved, size_t frameCount) {
  if (!isOpen() || outInterleaved == nullptr || frameCount == 0 || outputChannels_ <= 0) {
    return 0;
  }
  ma_uint64 framesRead = 0;
  ma_decoder_read_pcm_frames(
      decoder_.get(), outInterleaved, static_cast<ma_uint64>(frameCount), &framesRead);
  framePosition_ += static_cast<int64_t>(framesRead);
  return static_cast<size_t>(framesRead);
}

DecoderResult MiniAudioDecoder::seekToTime(double seconds) {
  if (!isOpen() || outputSampleRate_ <= 0) {
    return Err("MiniAudioDecoder::seekToTime failed: decoder is not open");
  }
  if (!std::isfinite(seconds)) {
    return Err("MiniAudioDecoder::seekToTime failed: seconds is not finite");
  }
  const float dur = getDurationInSeconds();
  if (dur > 0 && std::isfinite(dur)) {
    seconds = std::clamp(seconds, 0.0, static_cast<double>(dur));
  } else {
    seconds = std::max(0.0, seconds);
  }

  const auto frame =
      static_cast<ma_uint64>(std::llround(seconds * static_cast<double>(outputSampleRate_)));
  const ma_result result = ma_decoder_seek_to_pcm_frame(decoder_.get(), frame);
  if (result != MA_SUCCESS) {
    return Err("MiniAudioDecoder::seekToTime failed: " + parseMiniAudioError(result));
  }
  framePosition_ = static_cast<int64_t>(frame);
  return Ok(None);
}

} // namespace audioapi::decoding::miniaudio
