#include <audioapi/android/encoding/AndroidEncoder.h>
#include <audioapi/encoding/PlatformEncoder.h>

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/dsp/r8brain/Resampler.hpp>
#include <audioapi/encoding/AudioFileProperties.h>
#include <audioapi/encoding/utils/AdtsHeader.h>
#include <audioapi/encoding/utils/ChannelRemixer.h>
#include <audioapi/utils/Constants.h>
#include <audioapi/utils/files/FileSystem.hpp>

#if !RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED
#include <audioapi/encoding/utils/VorbisChannelOrder.h>
#include <audioapi/external/include/vorbis/vorbisenc.h>
#endif

#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <media/NdkMediaMuxer.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// AMediaMuxer writes Ogg from API level 34 on. The constant arrived in the NDK headers at the
// same level, so a numeric fallback keeps older NDKs compiling; the device OS still decides at
// runtime.
#ifndef AMEDIAMUXER_OUTPUT_FORMAT_OGG
#define AMEDIAMUXER_OUTPUT_FORMAT_OGG 4
#endif

// NOLINTBEGIN

namespace audioapi::android::encoding {
namespace {

int16_t floatToS16(float sample) {
  float clamped = std::max(-1.0f, std::min(1.0f, sample));
  return static_cast<int16_t>(clamped * 32767.0f);
}

struct MediaCodecDeleter {
  void operator()(AMediaCodec *codec) const {
    if (codec != nullptr) {
      AMediaCodec_stop(codec);
      AMediaCodec_delete(codec);
    }
  }
};
using MediaCodecPtr = std::unique_ptr<AMediaCodec, MediaCodecDeleter>;

/// RIFF/WAVE header for the interleaved PCM WavBackend writes. Above 2 channels it is
/// WAVE_FORMAT_EXTENSIBLE, whose channel mask names the speakers of the WAVE order the encoder
/// takes.
namespace wav {

constexpr size_t CANONICAL_HEADER_SIZE = 44;
constexpr size_t EXTENSIBLE_HEADER_SIZE = 68;

struct PcmFormat {
  int sampleRate = 0;
  int channelCount = 0;
  int bytesPerSample = 0;
  /// IEEE float samples rather than signed integers.
  bool isFloat = false;
};

constexpr uint16_t WAVE_FORMAT_PCM = 1;
constexpr uint16_t WAVE_FORMAT_IEEE_FLOAT = 3;
constexpr uint16_t WAVE_FORMAT_EXTENSIBLE = 0xFFFE;
constexpr uint32_t CANONICAL_FMT_SIZE = 16;
constexpr uint32_t EXTENSIBLE_FMT_SIZE = 40;
constexpr uint16_t EXTENSION_SIZE = 22;
/// RIFF and size, which the RIFF chunk size does not count.
constexpr size_t RIFF_PREAMBLE_SIZE = 8;
constexpr unsigned int BITS_PER_BYTE = 8;
constexpr unsigned int BYTE_MASK = 0xFFU;
/// The KSDATAFORMAT sub-format GUID after its leading format tag.
constexpr std::array<uint8_t, 14> SUB_FORMAT_GUID_SUFFIX =
    {0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};

void appendLittleEndian(std::vector<uint8_t> &out, uint32_t value, unsigned int byteCount) {
  for (unsigned int byte = 0; byte < byteCount; ++byte) {
    out.push_back(static_cast<uint8_t>((value >> (byte * BITS_PER_BYTE)) & BYTE_MASK));
  }
}

void appendLe16(std::vector<uint8_t> &out, uint16_t value) {
  appendLittleEndian(out, value, sizeof(uint16_t));
}

void appendLe32(std::vector<uint8_t> &out, uint32_t value) {
  appendLittleEndian(out, value, sizeof(uint32_t));
}

void appendTag(std::vector<uint8_t> &out, const char (&tag)[5]) {
  out.insert(out.end(), tag, tag + 4);
}

/// Speakers of the WAVE channel order: the masks iOS writes, except quad, which iOS leaves
/// unassigned. 0 for mono, stereo and counts with no order.
uint32_t channelMask(int channelCount) {
  switch (channelCount) {
    case 3:
      return 0x7; // FL FR FC
    case 4:
      return 0x33; // FL FR BL BR, the standard quad mask
    case 5:
      return 0x607; // FL FR FC SL SR
    case 6:
      return 0x60F; // FL FR FC LFE SL SR
    case 7:
      return 0x70F; // FL FR FC LFE BC SL SR
    case 8:
      return 0x63F; // FL FR FC LFE BL BR SL SR
    default:
      return 0;
  }
}

/// CANONICAL_HEADER_SIZE up to 2 channels, EXTENSIBLE_HEADER_SIZE above.
size_t headerSize(const PcmFormat &format) {
  return format.channelCount > 2 ? EXTENSIBLE_HEADER_SIZE : CANONICAL_HEADER_SIZE;
}

/// The header for @p dataBytes bytes of samples, headerSize(format) bytes long.
std::vector<uint8_t> makeHeader(const PcmFormat &format, size_t dataBytes) {
  const bool extensible = headerSize(format) == EXTENSIBLE_HEADER_SIZE;
  const uint16_t formatTag = format.isFloat ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM;
  const auto bitsPerSample = static_cast<uint16_t>(format.bytesPerSample * BITS_PER_BYTE);
  const auto blockAlign = static_cast<uint16_t>(format.channelCount * format.bytesPerSample);

  // RIFF sizes are 32-bit. Past 4 GiB they stay at the maximum instead of wrapping to a small
  // value, so readers that trust the header still get the first 4 GiB.
  const size_t riffOverhead = headerSize(format) - RIFF_PREAMBLE_SIZE;
  const auto declaredData =
      static_cast<uint32_t>(std::min<size_t>(dataBytes, UINT32_MAX - riffOverhead));

  std::vector<uint8_t> header;
  header.reserve(headerSize(format));
  appendTag(header, "RIFF");
  appendLe32(header, static_cast<uint32_t>(riffOverhead + declaredData));
  appendTag(header, "WAVE");

  appendTag(header, "fmt ");
  appendLe32(header, extensible ? EXTENSIBLE_FMT_SIZE : CANONICAL_FMT_SIZE);
  appendLe16(header, extensible ? WAVE_FORMAT_EXTENSIBLE : formatTag);
  appendLe16(header, static_cast<uint16_t>(format.channelCount));
  appendLe32(header, static_cast<uint32_t>(format.sampleRate));
  appendLe32(header, static_cast<uint32_t>(format.sampleRate) * blockAlign);
  appendLe16(header, blockAlign);
  appendLe16(header, bitsPerSample);
  if (extensible) {
    appendLe16(header, EXTENSION_SIZE);
    appendLe16(header, bitsPerSample); // valid bits per sample
    appendLe32(header, channelMask(format.channelCount));
    appendLe16(header, formatTag);
    header.insert(header.end(), SUB_FORMAT_GUID_SUFFIX.begin(), SUB_FORMAT_GUID_SUFFIX.end());
  }

  appendTag(header, "data");
  appendLe32(header, declaredData);
  return header;
}

} // namespace wav

/// For each channel the AAC encoder takes, the WAVE-order input channel that feeds it.
/// c2.android.aac.encoder reads its input in the MPEG order of the channel configuration
/// (ISO/IEC 14496-3 Table 1.19): C L R, then the surrounds, LFE last. Configurations 4 (C L R Cs)
/// and 7 (7.1 with a front-center pair) hold other speakers than the input's 4 and 8 channels, and
/// none has 7, so those counts have no entry.
std::optional<std::vector<size_t>> aacOrderSource(int channelCount) {
  switch (channelCount) {
    case 1:
      return std::vector<size_t>{0};
    case 2:
      return std::vector<size_t>{0, 1};
    case 3:
      return std::vector<size_t>{2, 0, 1}; // C L R <- L R C
    case 5:
      return std::vector<size_t>{2, 0, 1, 3, 4}; // C L R Ls Rs <- L R C Ls Rs
    case 6:
      return std::vector<size_t>{2, 0, 1, 4, 5, 3}; // C L R Ls Rs LFE <- L R C LFE Ls Rs
    default:
      return std::nullopt;
  }
}

} // namespace

// ---------------------------------------------------------------------------
// Backend interface
// ---------------------------------------------------------------------------

class IEncoderBackend {
 public:
  virtual ~IEncoderBackend() = default;

  // Opens the backend. `desired` comes from the encoder settings; the backend may
  // override it (e.g. Opus) via `effective`, which the caller then resamples/channel-maps to.
  // A failure after the file is created removes it, per AudioEncoder::open.
  virtual Result<NoneType, std::string> open(
      const AudioLayout &desired,
      const std::string &filePath,
      const audioapi::encoding::AudioFileProperties::EncodingConfig &encoding,
      const audioapi::encoding::EncoderOutputSpec &outputSpec,
      AudioLayout &effective) = 0;

  // Encodes the first numFrames frames of a buffer already in the backend's effective format.
  // Backends interleave while they quantize, so no separate interleave pass exists.
  virtual Result<NoneType, std::string> encode(const AudioBuffer &frames, int numFrames) = 0;

  virtual Result<NoneType, std::string> close() = 0;

  [[nodiscard]] virtual size_t getFileSizeBytes() const = 0;
};

// ---------------------------------------------------------------------------
// WAV (RIFF) backend — pure container writing, no third-party codec.
// ---------------------------------------------------------------------------

class WavBackend : public IEncoderBackend {
 public:
  ~WavBackend() override {
    if (file_ != nullptr) {
      (void)writeHeader();
      std::fclose(file_);
    }
  }

  Result<NoneType, std::string> open(
      const AudioLayout &desired,
      const std::string &filePath,
      const audioapi::encoding::AudioFileProperties::EncodingConfig &encoding,
      const audioapi::encoding::EncoderOutputSpec &outputSpec,
      AudioLayout &effective) override {
    (void)outputSpec;
    sampleRate_ = static_cast<int>(desired.sampleRate);
    channelCount_ = desired.channelCount;
    effective = desired;

    switch (encoding.bitDepth) {
      case audioapi::encoding::AudioFileProperties::BitDepth::Bit16:
        bytesPerSample_ = 2;
        isFloat_ = false;
        break;
      case audioapi::encoding::AudioFileProperties::BitDepth::Bit24:
        bytesPerSample_ = 3;
        isFloat_ = false;
        break;
      case audioapi::encoding::AudioFileProperties::BitDepth::Bit32:
      default:
        bytesPerSample_ = 4;
        isFloat_ = true;
        break;
    }

    file_ = std::fopen(filePath.c_str(), "wb");
    if (file_ == nullptr) {
      return Err("WavBackend: failed to open file for writing");
    }
    dataBytes_ = 0;
    headerRefreshBytes_ = static_cast<size_t>(sampleRate_) * channelCount_ * bytesPerSample_;
    if (!writeHeader()) {
      std::fclose(file_);
      file_ = nullptr;
      file_system::removeFile(filePath);
      return Err("WavBackend: failed to write the header");
    }
    return Ok(None);
  }

  Result<NoneType, std::string> encode(const AudioBuffer &frames, int numFrames) override {
    return writeSamples(numFrames, [&frames](size_t frame, size_t channel) {
      return (*frames.getChannel(channel))[frame];
    });
  }

  Result<NoneType, std::string> close() override {
    if (file_ == nullptr) {
      return Err("WavBackend: file not open");
    }
    const bool headerWritten = writeHeader();
    const bool closed = std::fclose(file_) == 0;
    file_ = nullptr;
    if (!headerWritten || !closed) {
      return Err("WavBackend: failed to finish the file");
    }
    return Ok(None);
  }

  [[nodiscard]] size_t getFileSizeBytes() const override {
    return wav::headerSize(pcmFormat()) + dataBytes_;
  }

 private:
  // Walks frames in file order and converts each sample straight into the scratch bytes, so
  // interleaving costs nothing extra whichever layout @p sampleAt reads from.
  template <typename SampleAt>
  Result<NoneType, std::string> writeSamples(int numFrames, SampleAt sampleAt) {
    if (file_ == nullptr) {
      return Err("WavBackend: file not open");
    }
    if (appendPositionLost_) {
      return Err("WavBackend: lost the write position after a failed header update");
    }
    const auto frames = static_cast<size_t>(numFrames);
    const auto channels = static_cast<size_t>(channelCount_);
    scratch_.resize(frames * channels * bytesPerSample_);
    uint8_t *out = scratch_.data();

    for (size_t frame = 0; frame < frames; ++frame) {
      for (size_t channel = 0; channel < channels; ++channel) {
        out = writeSample(out, sampleAt(frame, channel));
      }
    }

    size_t written = std::fwrite(scratch_.data(), 1, scratch_.size(), file_);
    if (written != scratch_.size()) {
      return Err("WavBackend: short write");
    }
    dataBytes_ += scratch_.size();
    // The header is otherwise only right after close(); refreshing it once per second of audio
    // keeps a recording that is killed mid-way playable up to about its last second.
    if (dataBytes_ - dataBytesInHeader_ >= headerRefreshBytes_ && !writeHeader()) {
      return Err("WavBackend: failed to update the header");
    }
    return Ok(None);
  }

  [[nodiscard]] uint8_t *writeSample(uint8_t *out, float sample) const {
    if (isFloat_) {
      std::memcpy(out, &sample, sizeof(float));
      return out + 4;
    }
    if (bytesPerSample_ == 2) {
      int16_t v = floatToS16(sample);
      std::memcpy(out, &v, sizeof(int16_t));
      return out + 2;
    }
    // 24-bit little-endian PCM
    float clamped = std::max(-1.0f, std::min(1.0f, sample));
    auto v = static_cast<int32_t>(clamped * 8388607.0f);
    out[0] = static_cast<uint8_t>(v & 0xFF);
    out[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    out[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    return out + 3;
  }

  [[nodiscard]] wav::PcmFormat pcmFormat() const {
    return {
        .sampleRate = sampleRate_,
        .channelCount = channelCount_,
        .bytesPerSample = bytesPerSample_,
        .isFloat = isFloat_};
  }

  /// Writes the header for the data so far at the start of the file and flushes, leaving the
  /// write position at the end.
  [[nodiscard]] bool writeHeader() {
    const auto header = wav::makeHeader(pcmFormat(), dataBytes_);
    const bool headerWritten = std::fseek(file_, 0, SEEK_SET) == 0 &&
        std::fwrite(header.data(), 1, header.size(), file_) == header.size();
    // Back to the end even after a failed header write, or the next PCM would overwrite the
    // header and the samples after it.
    appendPositionLost_ = std::fseek(file_, 0, SEEK_END) != 0;
    if (!headerWritten || appendPositionLost_ || std::fflush(file_) != 0) {
      return false;
    }
    dataBytesInHeader_ = dataBytes_;
    return true;
  }

  std::FILE *file_{nullptr};
  int sampleRate_{0};
  int channelCount_{0};
  int bytesPerSample_{2};
  bool isFloat_{false};
  size_t dataBytes_{0};
  size_t dataBytesInHeader_{0};
  size_t headerRefreshBytes_{0};
  bool appendPositionLost_{false};
  std::vector<uint8_t> scratch_;
};

// ---------------------------------------------------------------------------
// MediaCodec base — shared PCM → codec pumping.
// ---------------------------------------------------------------------------

struct CodecOptions {
  /// Float input instead of 16-bit. The system FLAC encoder writes 24-bit FLAC from float
  /// input (Android 10 and later; older versions convert it to 16-bit first).
  bool floatPcm = false;
  /// 0-8, or -1 to leave the codec default (5 for FLAC).
  int flacCompressionLevel = -1;
};

class MediaCodecBackend : public IEncoderBackend {
 public:
  Result<NoneType, std::string> encode(const AudioBuffer &frames, int numFrames) override {
    return queueAndPump(numFrames, [this, &frames](size_t frame, size_t channel) {
      return (*frames.getChannel(sourceChannel_[channel]))[frame];
    });
  }

  Result<NoneType, std::string> close() override {
    if (codec_ == nullptr) {
      return Ok(None);
    }
    // finalize() releases the codec, muxer and file, so it runs even when draining failed.
    auto drained = drainToEndOfStream();
    auto finalized = finalize();
    return drained.is_err() ? drained : finalized;
  }

 protected:
  // Subclass hooks.
  virtual Result<NoneType, std::string> onFormatChanged(AMediaFormat *outputFormat) = 0;
  virtual Result<NoneType, std::string> onEncodedSample(
      const uint8_t *data,
      const AMediaCodecBufferInfo &info) = 0;
  virtual Result<NoneType, std::string> finalize() = 0;

  // Creates + starts the encoder for `mime` at the given format.
  Result<NoneType, std::string> startCodec(
      const char *mime,
      int sampleRate,
      int channelCount,
      int bitRate,
      bool isAac,
      const CodecOptions &options = {}) {
    sampleRate_ = sampleRate;
    channelCount_ = channelCount;
    floatPcm_ = options.floatPcm;
    sourceChannel_.resize(static_cast<size_t>(channelCount));
    std::iota(sourceChannel_.begin(), sourceChannel_.end(), 0);
    if (isAac) {
      auto aacOrder = aacOrderSource(channelCount);
      if (!aacOrder) {
        return Err(
            "The AAC encoder has no " + std::to_string(channelCount) +
            "-channel layout with the input's speakers; use 1, 2, 3, 5 or 6 channels");
      }
      sourceChannel_ = std::move(*aacOrder);
    }

    AMediaFormat *format = AMediaFormat_new();
    AMediaFormat_setString(format, AMEDIAFORMAT_KEY_MIME, mime);
    AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_SAMPLE_RATE, sampleRate);
    AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, channelCount);
    // MediaCodec AAC encoders reject a format without a bit rate.
    if (isAac && bitRate <= 0) {
      bitRate = std::min(sampleRate * AAC_DEFAULT_BITS_PER_SAMPLE, AAC_MAX_DEFAULT_BIT_RATE) *
          channelCount;
    }
    if (bitRate > 0) {
      AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_BIT_RATE, bitRate);
    }
    AMediaFormat_setInt32(
        format, "pcm-encoding", floatPcm_ ? PCM_ENCODING_FLOAT : PCM_ENCODING_16BIT);
    if (options.flacCompressionLevel >= 0) {
      // Codec2 fails configure() for a level outside 0-8.
      AMediaFormat_setInt32(
          format,
          AMEDIAFORMAT_KEY_FLAC_COMPRESSION_LEVEL,
          std::clamp(options.flacCompressionLevel, 0, FLAC_MAX_COMPRESSION_LEVEL));
    }
    if (isAac) {
      AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_AAC_PROFILE, AAC_PROFILE_LC);
    }

    AMediaCodec *codec = AMediaCodec_createEncoderByType(mime);
    if (codec == nullptr) {
      AMediaFormat_delete(format);
      return Err(std::string("No system encoder available for ") + mime);
    }
    media_status_t status =
        AMediaCodec_configure(codec, format, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE);
    AMediaFormat_delete(format);
    // A device's encoder may take fewer channels than the format allows: it either refuses the
    // format or configures fewer channels, and would then read the interleaved input as them.
    const int configuredChannels = status == AMEDIA_OK ? configuredChannelCount(codec) : 0;
    if (status != AMEDIA_OK || (configuredChannels != 0 && configuredChannels != channelCount)) {
      AMediaCodec_delete(codec);
      return Err(
          std::string("The device's ") + mime + " encoder does not accept " +
          std::to_string(channelCount) + " channel(s) at " + std::to_string(sampleRate) + " Hz");
    }
    if (AMediaCodec_start(codec) != AMEDIA_OK) {
      AMediaCodec_delete(codec);
      return Err(std::string("Failed to start encoder for ") + mime);
    }
    codec_.reset(codec);
    return Ok(None);
  }

  AMediaCodec *codec() {
    return codec_.get();
  }

  /// The channel count @p codec configured itself for, or 0 when it does not say.
  static int configuredChannelCount(AMediaCodec *codec) {
    AMediaFormat *format = AMediaCodec_getOutputFormat(codec);
    int32_t channelCount = 0;
    if (format != nullptr) {
      AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &channelCount);
      AMediaFormat_delete(format);
    }
    return channelCount;
  }

 private:
  // Keeps feeding (to queue any remaining PCM and the end-of-stream marker) and draining until
  // the codec reports EOS on the output, or until it makes no progress for too long (a stuck
  // codec), which leaves the file short.
  Result<NoneType, std::string> drainToEndOfStream() {
    int stagnation = 0;
    while (!outputDone_ && stagnation < MAX_TRY_AGAIN_AT_EOS) {
      const size_t drainedBefore = drainCount_;
      const bool inputWasEnded = inputEnded_;

      auto pumped = feedInput(true).and_then([this] { return drainOutput(true); });
      if (pumped.is_err()) {
        return pumped;
      }

      const bool madeProgress = drainCount_ != drainedBefore || (inputEnded_ && !inputWasEnded);
      stagnation = madeProgress ? 0 : stagnation + 1;
    }
    if (!outputDone_) {
      return Err("MediaCodecBackend: the encoder stopped before writing all audio");
    }
    return Ok(None);
  }

  [[nodiscard]] size_t bytesPerFrame() const {
    return static_cast<size_t>(channelCount_) * (floatPcm_ ? sizeof(float) : sizeof(int16_t));
  }

  // Writes interleaved PCM (16-bit or float) in frame order, so a planar source is interleaved
  // in the same pass, then pumps the codec.
  template <typename SampleAt>
  Result<NoneType, std::string> queueAndPump(int numFrames, SampleAt sampleAt) {
    if (codec_ == nullptr) {
      return Err("MediaCodecBackend: codec not started");
    }
    const auto frames = static_cast<size_t>(numFrames);
    const auto channels = static_cast<size_t>(channelCount_);
    const size_t byteOffset = pcmLeftover_.size();
    pcmLeftover_.resize(byteOffset + frames * bytesPerFrame());
    if (floatPcm_) {
      // The encoder clamps float input itself.
      auto *dst = reinterpret_cast<float *>(pcmLeftover_.data() + byteOffset);
      for (size_t frame = 0; frame < frames; ++frame) {
        for (size_t channel = 0; channel < channels; ++channel) {
          *dst++ = sampleAt(frame, channel);
        }
      }
    } else {
      auto *dst = reinterpret_cast<int16_t *>(pcmLeftover_.data() + byteOffset);
      for (size_t frame = 0; frame < frames; ++frame) {
        for (size_t channel = 0; channel < channels; ++channel) {
          *dst++ = floatToS16(sampleAt(frame, channel));
        }
      }
    }

    return feedInput(false).and_then([this] { return drainOutput(false); });
  }

  Result<NoneType, std::string> feedInput(bool endOfStream) {
    auto *codec = codec_.get();
    size_t cursor = 0;
    Result<NoneType, std::string> result = Ok(None);
    while (cursor < pcmLeftover_.size() || (endOfStream && !inputEnded_)) {
      const ssize_t inIndex = AMediaCodec_dequeueInputBuffer(codec, STREAM_TIMEOUT_US);
      if (inIndex == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
        break; // no input buffer free right now
      }
      if (inIndex < 0) {
        result =
            Err("MediaCodecBackend: dequeueInputBuffer failed (" + std::to_string(inIndex) + ")");
        break;
      }
      size_t bufSize = 0;
      uint8_t *buf = AMediaCodec_getInputBuffer(codec, static_cast<size_t>(inIndex), &bufSize);
      if (buf == nullptr) {
        result = Err("MediaCodecBackend: null input buffer");
        break;
      }

      // Whole frames only, so a frame never straddles two input buffers.
      const size_t remaining = pcmLeftover_.size() - cursor;
      const size_t toCopy = std::min(remaining, bufSize - bufSize % bytesPerFrame());
      if (toCopy > 0) {
        std::memcpy(buf, pcmLeftover_.data() + cursor, toCopy);
      }

      const int64_t ptsUs = static_cast<int64_t>(
          static_cast<double>(framesFed_) * 1e6 / static_cast<double>(sampleRate_));

      const bool lastChunk = endOfStream && (cursor + toCopy >= pcmLeftover_.size());
      const uint32_t flags = lastChunk ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0;

      const media_status_t queued = AMediaCodec_queueInputBuffer(
          codec, static_cast<size_t>(inIndex), 0, toCopy, ptsUs, flags);
      if (queued != AMEDIA_OK) {
        result = Err("MediaCodecBackend: queueInputBuffer failed (" + std::to_string(queued) + ")");
        break;
      }

      inputEnded_ = inputEnded_ || lastChunk;
      if (channelCount_ > 0) {
        framesFed_ += toCopy / bytesPerFrame();
      }
      cursor += toCopy;

      if (lastChunk) {
        break;
      }
    }

    // Also on an error: the codec already holds these bytes, and feeding them again would
    // repeat them at a later timestamp.
    pcmLeftover_.erase(
        pcmLeftover_.begin(), pcmLeftover_.begin() + static_cast<std::ptrdiff_t>(cursor));
    return result;
  }

  Result<NoneType, std::string> drainOutput(bool endOfStream) {
    auto *codec = codec_.get();
    const int64_t timeout = endOfStream ? DRAIN_TIMEOUT_US : STREAM_TIMEOUT_US;

    while (true) {
      AMediaCodecBufferInfo info{};
      const ssize_t outIndex = AMediaCodec_dequeueOutputBuffer(codec, &info, timeout);
      if (outIndex >= 0) {
        ++drainCount_;
        size_t outSize = 0;
        uint8_t *outBuf =
            AMediaCodec_getOutputBuffer(codec, static_cast<size_t>(outIndex), &outSize);
        if (outBuf != nullptr && info.size > 0) {
          auto written = onEncodedSample(outBuf, info);
          if (written.is_err()) {
            AMediaCodec_releaseOutputBuffer(codec, static_cast<size_t>(outIndex), false);
            return written;
          }
        }
        AMediaCodec_releaseOutputBuffer(codec, static_cast<size_t>(outIndex), false);
        if ((info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0) {
          outputDone_ = true;
          break;
        }
      } else if (outIndex == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
        AMediaFormat *outFormat = AMediaCodec_getOutputFormat(codec);
        auto started = onFormatChanged(outFormat);
        AMediaFormat_delete(outFormat);
        if (started.is_err()) {
          return started;
        }
      } else if (outIndex == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
        continue; // getOutputBuffer always looks buffers up afresh
      } else if (outIndex == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
        break;
      } else {
        return Err(
            "MediaCodecBackend: dequeueOutputBuffer failed (" + std::to_string(outIndex) + ")");
      }
    }
    return Ok(None);
  }

 protected:
  MediaCodecPtr codec_;
  int sampleRate_{0};
  int channelCount_{0};
  /// The input channel each encoder channel reads; identity except for AAC.
  std::vector<size_t> sourceChannel_;

 private:
  static constexpr int64_t STREAM_TIMEOUT_US = 0;
  static constexpr int64_t DRAIN_TIMEOUT_US = 10000;
  static constexpr int MAX_TRY_AGAIN_AT_EOS = 200;
  static constexpr int AAC_PROFILE_LC = 2; // MediaCodecInfo.CodecProfileLevel.AACObjectLC
  static constexpr int AAC_DEFAULT_BITS_PER_SAMPLE = 2;
  static constexpr int AAC_MAX_DEFAULT_BIT_RATE = 96000; // per channel
  static constexpr int PCM_ENCODING_16BIT = 2;           // AudioFormat.ENCODING_PCM_16BIT
  static constexpr int PCM_ENCODING_FLOAT = 4;           // AudioFormat.ENCODING_PCM_FLOAT
  static constexpr int FLAC_MAX_COMPRESSION_LEVEL = 8;

  std::vector<uint8_t> pcmLeftover_;
  bool floatPcm_{false};
  uint64_t framesFed_{0};
  bool inputEnded_{false};
  bool outputDone_{false};
  size_t drainCount_{0};
};

// ---------------------------------------------------------------------------
// AMediaMuxer writing one track to a file it owns.
// ---------------------------------------------------------------------------

class MuxerFile {
 public:
  MuxerFile() = default;
  MuxerFile(const MuxerFile &) = delete;
  MuxerFile &operator=(const MuxerFile &) = delete;
  ~MuxerFile() {
    (void)finish();
  }

  /// Creates the file; on failure leaves none behind.
  Result<NoneType, std::string> open(const std::string &filePath, int outputFormat) {
    // AMediaMuxer refuses WebM output on a descriptor it cannot also read.
    fd_ = ::open(filePath.c_str(), O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (fd_ < 0) {
      return Err("Muxer: failed to open file descriptor");
    }
    muxer_ = AMediaMuxer_new(fd_, static_cast<OutputFormat>(outputFormat));
    if (muxer_ == nullptr) {
      ::close(fd_);
      fd_ = -1;
      file_system::removeFile(filePath);
      return Err("Muxer: failed to create muxer");
    }
    return Ok(None);
  }

  /// Adds the track and starts the muxer; samples can be written after it.
  Result<NoneType, std::string> start(AMediaFormat *trackFormat) {
    trackIndex_ = AMediaMuxer_addTrack(muxer_, trackFormat);
    if (trackIndex_ < 0) {
      return Err("Muxer: addTrack failed");
    }
    if (AMediaMuxer_start(muxer_) != AMEDIA_OK) {
      return Err("Muxer: muxer start failed");
    }
    started_ = true;
    return Ok(None);
  }

  [[nodiscard]] bool isStarted() const {
    return started_;
  }

  /// @p data is the buffer @p info.offset counts from.
  Result<NoneType, std::string> write(const uint8_t *data, const AMediaCodecBufferInfo &info) {
    AMediaCodecBufferInfo writeInfo = info;
    if (AMediaMuxer_writeSampleData(muxer_, static_cast<size_t>(trackIndex_), data, &writeInfo) !=
        AMEDIA_OK) {
      return Err("Muxer: writeSampleData failed");
    }
    return Ok(None);
  }

  /// Writes the container index and closes the file. Safe to call more than once.
  Result<NoneType, std::string> finish() {
    Result<NoneType, std::string> result = Ok(None);
    if (muxer_ != nullptr) {
      // stop() writes the container index; without it the file cannot be played.
      if (started_ && AMediaMuxer_stop(muxer_) != AMEDIA_OK) {
        result = Err("Muxer: muxer stop failed");
      }
      started_ = false;
      AMediaMuxer_delete(muxer_);
      muxer_ = nullptr;
    }
    if (fd_ >= 0) {
      if (::close(fd_) != 0 && result.is_ok()) {
        result = Err("Muxer: failed to close file");
      }
      fd_ = -1;
    }
    return result;
  }

 private:
  AMediaMuxer *muxer_{nullptr};
  int fd_{-1};
  ssize_t trackIndex_{-1};
  bool started_{false};
};

// ---------------------------------------------------------------------------
// Muxed backend — AAC in M4A, Opus and Vorbis in WebM, and Opus in Ogg (Android 14 and later)
// via AMediaMuxer. audioapi::encoding::createEncoder (EncoderFactory.cpp) sends Opus in Ogg to the bundled
// encoder instead whenever the build has it, so Ogg reaches this backend only without it. The same
// holds for Vorbis, which goes to VorbisWebmBackend.
// ---------------------------------------------------------------------------

class MuxedBackend : public MediaCodecBackend {
 public:
  ~MuxedBackend() override {
    (void)finalize();
  }

  Result<NoneType, std::string> open(
      const AudioLayout &desired,
      const std::string &filePath,
      const audioapi::encoding::AudioFileProperties::EncodingConfig &encoding,
      const audioapi::encoding::EncoderOutputSpec &outputSpec,
      AudioLayout &effective) override {
    effective = desired;
    const char *mime = "audio/mp4a-latm";
    bool isAac = false;
    int bitRate = static_cast<int>(encoding.bitRate);

    switch (outputSpec.codec) {
      case audioapi::encoding::AudioCodec::AAC:
        mime = "audio/mp4a-latm";
        isAac = true;
        muxerFormat_ = AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4;
        break;
      case audioapi::encoding::AudioCodec::OPUS:
        mime = "audio/opus";
        effective.sampleRate = 48000;
        if (bitRate <= 0) {
          bitRate = 96000;
        }
        if (outputSpec.container == audioapi::encoding::AudioContainer::WEBM) {
          muxerFormat_ = AMEDIAMUXER_OUTPUT_FORMAT_WEBM;
        } else {
          muxerFormat_ = AMEDIAMUXER_OUTPUT_FORMAT_OGG;
        }
        break;
      case audioapi::encoding::AudioCodec::VORBIS:
        mime = "audio/vorbis";
        if (bitRate <= 0) {
          bitRate = 128000;
        }
        muxerFormat_ = AMEDIAMUXER_OUTPUT_FORMAT_WEBM;
        break;
      default:
        return Err("MuxedBackend: unsupported codec");
    }

    auto opened = muxer_.open(filePath, muxerFormat_);
    if (opened.is_err()) {
      return opened;
    }

    auto started = startCodec(
        mime, static_cast<int>(effective.sampleRate), effective.channelCount, bitRate, isAac);
    if (started.is_err()) {
      (void)muxer_.finish();
      file_system::removeFile(filePath);
      return started;
    }
    filePath_ = filePath;
    return Ok(None);
  }

  [[nodiscard]] size_t getFileSizeBytes() const override {
    return file_system::fileSizeBytes(filePath_);
  }

 protected:
  Result<NoneType, std::string> onFormatChanged(AMediaFormat *outputFormat) override {
    return muxer_.isStarted() ? Result<NoneType, std::string>::Ok(None)
                              : muxer_.start(outputFormat);
  }

  Result<NoneType, std::string> onEncodedSample(
      const uint8_t *data,
      const AMediaCodecBufferInfo &info) override {
    // Codec-specific data is carried in the output format for the muxer; skip it.
    if ((info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) != 0) {
      return Ok(None);
    }
    if (!muxer_.isStarted()) {
      // Some encoders emit the first frame before a format-changed event; the
      // muxer must be started first.
      AMediaFormat *outFormat = AMediaCodec_getOutputFormat(codec());
      auto started = onFormatChanged(outFormat);
      AMediaFormat_delete(outFormat);
      if (started.is_err()) {
        return started;
      }
    }
    return muxer_.write(data, info);
  }

  Result<NoneType, std::string> finalize() override {
    codec_.reset();
    return muxer_.finish();
  }

 private:
  MuxerFile muxer_;
  int muxerFormat_{AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4};
  std::string filePath_;
};

#if !RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED

// ---------------------------------------------------------------------------
// Vorbis in WebM — the bundled libvorbisenc codes, AMediaMuxer writes the container. Android
// ships a Vorbis decoder but no Vorbis encoder, so MediaCodec cannot do it.
// ---------------------------------------------------------------------------

class VorbisWebmBackend : public IEncoderBackend {
 public:
  VorbisWebmBackend() = default;
  VorbisWebmBackend(const VorbisWebmBackend &) = delete;
  VorbisWebmBackend &operator=(const VorbisWebmBackend &) = delete;
  ~VorbisWebmBackend() override {
    (void)muxer_.finish();
    releaseCodec();
  }

  Result<NoneType, std::string> open(
      const AudioLayout &desired,
      const std::string &filePath,
      const audioapi::encoding::AudioFileProperties::EncodingConfig &encoding,
      const audioapi::encoding::EncoderOutputSpec &outputSpec,
      AudioLayout &effective) override {
    (void)outputSpec;
    effective = desired;
    channelCount_ = desired.channelCount;
    sampleRate_ = static_cast<int>(desired.sampleRate);
    if (channelCount_ < 1 || channelCount_ > audioapi::encoding::vorbis_order::MAX_CHANNELS) {
      return Err("Vorbis files hold 1 to 8 channels");
    }

    auto codecStarted = startCodec(static_cast<long>(encoding.bitRate));
    if (codecStarted.is_err()) {
      return codecStarted;
    }

    ogg_packet identification;
    ogg_packet comments;
    ogg_packet setup;
    vorbis_analysis_headerout(&dsp_, &comment_, &identification, &comments, &setup);

    auto opened = muxer_.open(filePath, AMEDIAMUXER_OUTPUT_FORMAT_WEBM);
    if (opened.is_err()) {
      releaseCodec();
      return opened;
    }
    // The muxer writes the comment header itself; MediaFormat carries the other two.
    AMediaFormat *format = AMediaFormat_new();
    AMediaFormat_setString(format, AMEDIAFORMAT_KEY_MIME, "audio/vorbis");
    AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_SAMPLE_RATE, sampleRate_);
    AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, channelCount_);
    AMediaFormat_setBuffer(
        format, "csd-0", identification.packet, static_cast<size_t>(identification.bytes));
    AMediaFormat_setBuffer(format, "csd-1", setup.packet, static_cast<size_t>(setup.bytes));
    auto muxerStarted = muxer_.start(format);
    AMediaFormat_delete(format);
    if (muxerStarted.is_err()) {
      (void)muxer_.finish();
      releaseCodec();
      file_system::removeFile(filePath);
      return muxerStarted;
    }
    filePath_ = filePath;
    return Ok(None);
  }

  Result<NoneType, std::string> encode(const AudioBuffer &frames, int numFrames) override {
    if (!codecReady_) {
      return Err("VorbisWebmBackend: encoder not open");
    }
    float **buffer = vorbis_analysis_buffer(&dsp_, numFrames);
    const auto &sourceChannel = audioapi::encoding::vorbis_order::kSourceChannel[channelCount_ - 1];
    for (int channel = 0; channel < channelCount_; ++channel) {
      const float *source = frames.getChannel(sourceChannel[channel])->begin();
      std::copy(source, source + numFrames, buffer[channel]);
    }
    vorbis_analysis_wrote(&dsp_, numFrames);
    return writePackets();
  }

  Result<NoneType, std::string> close() override {
    if (!codecReady_) {
      return Ok(None);
    }
    // Zero frames mark the end of the stream, so the last partial block is coded too.
    vorbis_analysis_wrote(&dsp_, 0);
    auto written = writePackets();
    auto finished = muxer_.finish();
    releaseCodec();
    return written.is_err() ? written : finished;
  }

  [[nodiscard]] size_t getFileSizeBytes() const override {
    return file_system::fileSizeBytes(filePath_);
  }

 private:
  /// libvorbis quality for an unset bit rate: about 128 kb/s for 44.1 kHz stereo, and valid for
  /// every channel count and sample rate, which a fixed bit rate is not.
  static constexpr float DEFAULT_QUALITY = 0.4F;
  /// MediaCodec.BUFFER_FLAG_KEY_FRAME: every Vorbis audio packet decodes on its own.
  static constexpr uint32_t KEY_FRAME_FLAG = 1;

  /// Bisection stops once the bit rates it narrows down to are this close.
  static constexpr long BIT_RATE_SEARCH_STEP = 1000;

  [[nodiscard]] bool acceptsBitRate(long bitRate) const {
    vorbis_info probe;
    vorbis_info_init(&probe);
    const bool accepted =
        vorbis_encode_setup_managed(&probe, channelCount_, sampleRate_, -1, bitRate, -1) == 0;
    vorbis_info_clear(&probe);
    return accepted;
  }

  /// libvorbis takes a bit rate only within the range its tuned modes cover for the channel count
  /// and sample rate: at 48 kHz about 32 to 240 kb/s per uncoupled channel, so 192 kb/s is too
  /// little for 7.1. Past either end of it, the nearest bit rate it takes.
  [[nodiscard]] long nearestAcceptedBitRate(long bitRate) const {
    if (acceptsBitRate(bitRate)) {
      return bitRate;
    }
    // A quality mode's bit rate is inside the range, so the end lies between it and the request.
    vorbis_info probe;
    vorbis_info_init(&probe);
    const bool hasQualityMode =
        vorbis_encode_init_vbr(&probe, channelCount_, sampleRate_, DEFAULT_QUALITY) == 0;
    long accepted = probe.bitrate_nominal;
    vorbis_info_clear(&probe);
    if (!hasQualityMode || accepted <= 0) {
      return bitRate;
    }
    long refused = bitRate;
    while (std::abs(accepted - refused) > BIT_RATE_SEARCH_STEP) {
      const long middle = std::midpoint(accepted, refused);
      (acceptsBitRate(middle) ? accepted : refused) = middle;
    }
    return accepted;
  }

  Result<NoneType, std::string> startCodec(long bitRate) {
    vorbis_info_init(&info_);
    const int status = bitRate > 0
        ? vorbis_encode_init(
              &info_, channelCount_, sampleRate_, -1, nearestAcceptedBitRate(bitRate), -1)
        : vorbis_encode_init_vbr(&info_, channelCount_, sampleRate_, DEFAULT_QUALITY);
    if (status != 0) {
      vorbis_info_clear(&info_);
      return Err(
          "The Vorbis encoder has no mode for " + std::to_string(channelCount_) +
          " channel(s) at " + std::to_string(sampleRate_) + " Hz");
    }
    vorbis_comment_init(&comment_);
    vorbis_analysis_init(&dsp_, &info_);
    vorbis_block_init(&dsp_, &block_);
    codecReady_ = true;
    return Ok(None);
  }

  void releaseCodec() {
    if (!codecReady_) {
      return;
    }
    vorbis_block_clear(&block_);
    vorbis_dsp_clear(&dsp_);
    vorbis_comment_clear(&comment_);
    vorbis_info_clear(&info_);
    codecReady_ = false;
  }

  /// Codes every block the analysis buffer holds and hands each packet to the muxer, stamped
  /// with the first frame it decodes to: the end position of the packet before it.
  Result<NoneType, std::string> writePackets() {
    while (vorbis_analysis_blockout(&dsp_, &block_) == 1) {
      vorbis_analysis(&block_, nullptr);
      vorbis_bitrate_addblock(&block_);
      ogg_packet packet;
      while (vorbis_bitrate_flushpacket(&dsp_, &packet) == 1) {
        const AMediaCodecBufferInfo info{
            .offset = 0,
            .size = static_cast<int32_t>(packet.bytes),
            .presentationTimeUs = packetStartFrame_ * 1'000'000 / sampleRate_,
            .flags = KEY_FRAME_FLAG,
        };
        auto written = muxer_.write(packet.packet, info);
        if (written.is_err()) {
          return written;
        }
        packetStartFrame_ = std::max<int64_t>(packetStartFrame_, packet.granulepos);
      }
    }
    return Ok(None);
  }

  vorbis_info info_{};
  vorbis_comment comment_{};
  vorbis_dsp_state dsp_{};
  vorbis_block block_{};
  bool codecReady_{false};
  int channelCount_{0};
  int sampleRate_{0};
  int64_t packetStartFrame_{0};
  MuxerFile muxer_;
  std::string filePath_;
};

#endif // !RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED

// ---------------------------------------------------------------------------
// FLAC backend — MediaCodec FLAC encoder, raw stream written to file.
// ---------------------------------------------------------------------------

class FlacBackend : public MediaCodecBackend {
 public:
  ~FlacBackend() override {
    (void)finalize();
  }

  Result<NoneType, std::string> open(
      const AudioLayout &desired,
      const std::string &filePath,
      const audioapi::encoding::AudioFileProperties::EncodingConfig &encoding,
      const audioapi::encoding::EncoderOutputSpec &outputSpec,
      AudioLayout &effective) override {
    (void)outputSpec;
    effective = desired;

    file_ = std::fopen(filePath.c_str(), "wb");
    if (file_ == nullptr) {
      return Err("FlacBackend: failed to open file for writing");
    }
    filePath_ = filePath;

    // FLAC has no MediaMuxer container; the codec emits "fLaC" + STREAMINFO as
    // codec-config, followed by raw FLAC frames — concatenating yields a valid
    // .flac file.
    int bitRate = 0; // lossless; ignored
    // 24-bit is the deepest the system encoder writes, so 32 bits ask for 24 as well.
    const bool deeperThan16Bit =
        encoding.bitDepth != audioapi::encoding::AudioFileProperties::BitDepth::Bit16;
    auto started = startCodec(
        "audio/flac",
        static_cast<int>(desired.sampleRate),
        desired.channelCount,
        bitRate,
        false,
        {.floatPcm = deeperThan16Bit, .flacCompressionLevel = encoding.flacCompressionLevel});
    if (started.is_err()) {
      std::fclose(file_);
      file_ = nullptr;
      file_system::removeFile(filePath);
      return started;
    }
    return Ok(None);
  }

  [[nodiscard]] size_t getFileSizeBytes() const override {
    return bytesWritten_;
  }

 protected:
  Result<NoneType, std::string> onFormatChanged(AMediaFormat *outputFormat) override {
    (void)outputFormat;
    return Ok(None);
  }

  Result<NoneType, std::string> onEncodedSample(
      const uint8_t *data,
      const AMediaCodecBufferInfo &info) override {
    if (file_ == nullptr) {
      return Err("FlacBackend: file not open");
    }
    size_t written = std::fwrite(data + info.offset, 1, static_cast<size_t>(info.size), file_);
    if (written != static_cast<size_t>(info.size)) {
      return Err("FlacBackend: short write");
    }
    bytesWritten_ += written;
    return Ok(None);
  }

  Result<NoneType, std::string> finalize() override {
    codec_.reset();
    if (file_ != nullptr) {
      const bool closed = std::fclose(file_) == 0;
      file_ = nullptr;
      if (!closed) {
        return Err("FlacBackend: failed to close file");
      }
    }
    return Ok(None);
  }

 private:
  std::FILE *file_{nullptr};
  std::string filePath_;
  size_t bytesWritten_{0};
};

// ---------------------------------------------------------------------------
// ADTS backend — MediaCodec AAC-LC encoder, each access unit written behind its own
// ADTS header. No muxer: the stream is complete after any frame, so a killed
// recording keeps everything up to its last complete frame.
// ---------------------------------------------------------------------------

class AdtsBackend : public MediaCodecBackend {
 public:
  Result<NoneType, std::string> open(
      const AudioLayout &desired,
      const std::string &filePath,
      const audioapi::encoding::AudioFileProperties::EncodingConfig &encoding,
      const audioapi::encoding::EncoderOutputSpec &outputSpec,
      AudioLayout &effective) override {
    (void)outputSpec;
    effective = desired;

    auto layoutResult = audioapi::encoding::adts::validateLayout(desired);
    if (layoutResult.is_err()) {
      return Err("AdtsBackend: " + layoutResult.unwrap_err());
    }
    samplingFrequencyIndex_ =
        *audioapi::encoding::adts::samplingFrequencyIndex(static_cast<int>(desired.sampleRate));

    file_.reset(std::fopen(filePath.c_str(), "wb"));
    if (file_ == nullptr) {
      return Err("AdtsBackend: failed to open file for writing");
    }

    auto started = startCodec(
        "audio/mp4a-latm",
        static_cast<int>(desired.sampleRate),
        desired.channelCount,
        static_cast<int>(encoding.bitRate),
        true);
    if (started.is_err()) {
      file_.reset();
      file_system::removeFile(filePath);
      return started;
    }
    return Ok(None);
  }

  [[nodiscard]] size_t getFileSizeBytes() const override {
    return bytesWritten_;
  }

 protected:
  Result<NoneType, std::string> onFormatChanged(AMediaFormat *outputFormat) override {
    (void)outputFormat;
    return Ok(None);
  }

  Result<NoneType, std::string> onEncodedSample(
      const uint8_t *data,
      const AMediaCodecBufferInfo &info) override {
    // The AudioSpecificConfig the codec emits first belongs in a container; ADTS headers
    // carry the same information per frame.
    if ((info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) != 0) {
      return Ok(None);
    }
    if (file_ == nullptr) {
      return Err("AdtsBackend: file not open");
    }

    const auto payloadSize = static_cast<size_t>(info.size);
    auto header =
        audioapi::encoding::adts::makeHeader(samplingFrequencyIndex_, channelCount_, payloadSize);
    if (!header.has_value()) {
      return Err("AdtsBackend: encoded frame too long for an ADTS header");
    }

    if (std::fwrite(header->data(), 1, header->size(), file_.get()) != header->size() ||
        std::fwrite(data + info.offset, 1, payloadSize, file_.get()) != payloadSize) {
      return Err("AdtsBackend: short write");
    }
    // Flushed per frame, so the crash-recoverability the format exists for holds at frame
    // granularity rather than at stdio's buffer size.
    if (std::fflush(file_.get()) != 0) {
      return Err("AdtsBackend: failed to flush file");
    }
    bytesWritten_ += header->size() + payloadSize;
    return Ok(None);
  }

  Result<NoneType, std::string> finalize() override {
    codec_.reset();
    if (file_ != nullptr && std::fclose(file_.release()) != 0) {
      return Err("AdtsBackend: failed to close file");
    }
    return Ok(None);
  }

 private:
  // Also closes the file when codec draining fails before finalize() is reached.
  std::unique_ptr<std::FILE, decltype(&std::fclose)> file_{nullptr, &std::fclose};
  uint8_t samplingFrequencyIndex_{0};
  size_t bytesWritten_{0};
};

// ---------------------------------------------------------------------------
// Conversion state — planar scratch for channel mapping and rate conversion, built at
// open() only when the input differs from the backend's effective format.
// ---------------------------------------------------------------------------

struct AndroidEncoder::ConversionState {
  ConversionState(const AudioLayout &input, const AudioLayout &output, size_t maxInputFrames)
      : maxInputFrames(maxInputFrames),
        inputSampleRate(input.sampleRate),
        remixer(input.channelCount, output.channelCount, maxInputFrames, input.sampleRate) {
    if (input.sampleRate != output.sampleRate) {
      resampler = std::make_unique<r8b::MultiChannelResampler>(
          input.sampleRate, output.sampleRate, output.channelCount, RESAMPLE_MAX_IN_FRAMES);
      resampled = std::make_unique<AudioBuffer>(
          static_cast<size_t>(std::max(1, resampler->getMaxOutLen())),
          output.channelCount,
          output.sampleRate);
      silence = std::make_unique<AudioBuffer>(
          r8b::DRAIN_STEP_FRAMES, output.channelCount, input.sampleRate);
    }
  }

  size_t maxInputFrames;
  float inputSampleRate;
  audioapi::encoding::ChannelRemixer remixer;
  // Rate conversion only.
  std::unique_ptr<r8b::MultiChannelResampler> resampler;
  std::unique_ptr<AudioBuffer> resampled;
  /// Input-rate zeros pushed through the resampler to flush its tail.
  std::unique_ptr<AudioBuffer> silence;
  int64_t resamplerInputFrames = 0;
  int64_t resamplerOutputFrames = 0;
};

// ---------------------------------------------------------------------------
// AndroidEncoder
// ---------------------------------------------------------------------------

AndroidEncoder::AndroidEncoder(const audioapi::encoding::EncoderSettings &settings)
    : audioapi::encoding::AudioEncoder(settings) {}

AndroidEncoder::~AndroidEncoder() {
  if (isOpen()) {
    (void)close();
  }
}

audioapi::encoding::OpenEncoderResult AndroidEncoder::open(
    const StreamFormat &inputFormat,
    const audioapi::encoding::EncoderOutputSpec &outputSpec,
    const std::string &filePath) {
  if (isOpen()) {
    return Err("Encoder already open");
  }
  if (inputFormat.layout.sampleRate <= 0 || inputFormat.layout.channelCount <= 0) {
    return Err("Invalid input format");
  }

  inputFormat_ = inputFormat;
  outputSpec_ = outputSpec;
  filePath_ = filePath;
  resetEncodedDuration();

  switch (outputSpec.codec) {
    case audioapi::encoding::AudioCodec::PCM:
      backend_ = std::make_unique<WavBackend>();
      break;
    case audioapi::encoding::AudioCodec::FLAC:
      backend_ = std::make_unique<FlacBackend>();
      break;
    case audioapi::encoding::AudioCodec::AAC:
      if (outputSpec.container == audioapi::encoding::AudioContainer::ADTS) {
        backend_ = std::make_unique<AdtsBackend>();
      } else {
        backend_ = std::make_unique<MuxedBackend>();
      }
      break;
    case audioapi::encoding::AudioCodec::OPUS:
      backend_ = std::make_unique<MuxedBackend>();
      break;
    case audioapi::encoding::AudioCodec::VORBIS:
#if !RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED
      backend_ = std::make_unique<VorbisWebmBackend>();
#else
      backend_ = std::make_unique<MuxedBackend>();
#endif
      break;
    default:
      return Err(std::string(toString(outputSpec.codec)) + " is not encodable on Android");
  }

  auto opened =
      backend_->open(settings_.fileLayout, filePath, settings_.encoding, outputSpec, outputLayout_);
  if (opened.is_err()) {
    backend_.reset();
    return Err(opened.unwrap_err());
  }

  return prepareConversion(inputFormat)
      .inspect_err([this] {
        (void)backend_->close();
        backend_.reset();
        file_system::removeFile(filePath_);
      })
      .map([this] {
        markOpen();
        return filePath_;
      });
}

audioapi::encoding::OpenEncoderResult AndroidEncoder::reprepareInput(
    const StreamFormat &inputFormat) {
  if (!isOpen() || backend_ == nullptr) {
    return Err("Encoder is not open");
  }
  if (inputFormat.layout.sampleRate <= 0 || inputFormat.layout.channelCount <= 0) {
    return Err("Invalid input format: sampleRate and channelCount must be greater than 0");
  }

  return prepareConversion(inputFormat).map([this] { return filePath_; });
}

Result<NoneType, std::string> AndroidEncoder::prepareConversion(const StreamFormat &inputFormat) {
  const AudioLayout &inputLayout = inputFormat.layout;
  if (inputLayout.channelCount > MAX_CHANNEL_COUNT ||
      outputLayout_.channelCount > MAX_CHANNEL_COUNT) {
    return Err("Channel count exceeds MAX_CHANNEL_COUNT");
  }
  const size_t maxInputFrames = std::max<size_t>(inputFormat.maxFramesPerBuffer, 1);

  // The resampler runs after the remix, on output channels, so a channel-only change keeps it.
  if (conversion_ != nullptr && conversion_->resampler != nullptr &&
      conversion_->inputSampleRate == inputLayout.sampleRate) {
    conversion_->maxInputFrames = maxInputFrames;
    conversion_->remixer = audioapi::encoding::ChannelRemixer(
        inputLayout.channelCount,
        outputLayout_.channelCount,
        maxInputFrames,
        inputLayout.sampleRate);
    return Ok(None);
  }

  // Replacing the resampler would drop the group delay it still holds back.
  auto drainResult = drainResampler();
  if (drainResult.is_err()) {
    noteFormatChangeLoss(drainResult.unwrap_err());
    return drainResult;
  }

  if (inputLayout == outputLayout_) {
    conversion_.reset();
    return Ok(None);
  }
  conversion_ = std::make_unique<ConversionState>(inputLayout, outputLayout_, maxInputFrames);
  return Ok(None);
}

/// r8brain compensates its latency by holding back a group delay's worth of output, so the
/// last input frames only come out once silence is pushed after them.
Result<NoneType, std::string> AndroidEncoder::drainResampler() {
  if (conversion_ == nullptr || conversion_->resampler == nullptr) {
    return Ok(None);
  }
  ConversionState &state = *conversion_;
  Result<NoneType, std::string> result = Ok(None);
  state.resampler->drain(
      *state.silence,
      *state.resampled,
      state.resamplerInputFrames,
      state.resamplerOutputFrames,
      [&](const AudioBuffer &frames, int count) {
        result = backend_->encode(frames, count);
        return result.is_ok();
      });
  return result;
}

Result<NoneType, std::string> AndroidEncoder::encodeConverted(
    const AudioBuffer &input,
    int numFrames) {
  ConversionState &state = *conversion_;
  const auto frames = static_cast<size_t>(numFrames);
  if (frames > state.maxInputFrames) {
    return Err("Encode input exceeds the buffer size declared at open()");
  }

  const AudioBuffer &remixed = state.remixer.remix(input, frames);

  if (state.resampler == nullptr) {
    return backend_->encode(remixed, numFrames);
  }

  int consumed = 0;
  while (consumed < numFrames) {
    const int chunk = std::min(numFrames - consumed, RESAMPLE_MAX_IN_FRAMES);
    const int produced =
        state.resampler->process(remixed, static_cast<size_t>(consumed), chunk, *state.resampled);
    consumed += chunk;
    state.resamplerInputFrames += chunk;
    if (produced <= 0) {
      continue;
    }
    state.resamplerOutputFrames += produced;
    auto encoded = backend_->encode(*state.resampled, produced);
    if (encoded.is_err()) {
      return encoded;
    }
  }
  return Ok(None);
}

audioapi::encoding::EncodeResult AndroidEncoder::encode(const AudioBuffer &input, int numFrames) {
  if (!isOpen() || backend_ == nullptr) {
    return Err("Encoder is not open");
  }
  if (numFrames <= 0) {
    return Err("Invalid encode input");
  }

  // Frames already in the backend's format go straight through; the backend interleaves
  // while it quantizes, so no layout pass happens here (see encodeConverted).
  auto encoded = conversion_ != nullptr ? encodeConverted(input, numFrames)
                                        : backend_->encode(input, numFrames);
  return std::move(encoded).map([this, numFrames] {
    addEncodedFrames(static_cast<size_t>(numFrames));
    return static_cast<size_t>(numFrames);
  });
}

audioapi::encoding::CloseEncoderResult AndroidEncoder::close() {
  if (!isOpen() || backend_ == nullptr) {
    return Err("Encoder is not open");
  }
  markClosed();

  auto drained = drainResampler();
  auto closed = backend_->close();
  const size_t sizeBytes = backend_->getFileSizeBytes();
  const double durationSeconds = getEncodedDurationSeconds();
  backend_.reset();
  conversion_.reset();
  resetEncodedDuration();

  if (drained.is_err()) {
    return Err(drained.unwrap_err());
  }
  if (closed.is_err()) {
    return Err(closed.unwrap_err());
  }

  const double sizeMB = static_cast<double>(sizeBytes) / (1024.0 * 1024.0);
  return Ok(std::make_tuple(sizeMB, durationSeconds));
}

size_t AndroidEncoder::getFileSizeBytes() const {
  if (backend_ == nullptr) {
    return 0;
  }
  return backend_->getFileSizeBytes();
}

} // namespace audioapi::android::encoding

namespace audioapi::encoding {

std::unique_ptr<AudioEncoder> createPlatformEncoder(const EncoderSettings &settings) {
  return std::make_unique<android::encoding::AndroidEncoder>(settings);
}

std::span<const AudioFileProperties::FileFormat> platformEncoderFormats() {
  static constexpr std::array FORMATS = {
      AudioFileProperties::FileFormat::WAV,
      AudioFileProperties::FileFormat::M4A,
      AudioFileProperties::FileFormat::FLAC,
      // Only without the bundled encoder: AMediaMuxer writes it on Android 14 and later.
      AudioFileProperties::FileFormat::OPUS_OGG,
      AudioFileProperties::FileFormat::OPUS_WEBM,
      AudioFileProperties::FileFormat::VORBIS_WEBM,
      AudioFileProperties::FileFormat::ADTS,
  };
  return FORMATS;
}

} // namespace audioapi::encoding
// NOLINTEND
