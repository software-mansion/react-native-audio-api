#include <audioapi/encoding/OggOpusEncoder.h>

#if !RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED

#include <audioapi/core/utils/Constants.h>
#include <audioapi/dsp/r8brain/Resampler.hpp>
#include <audioapi/encoding/ChannelRemixer.h>
#include <audioapi/encoding/EncoderOutputSpec.h>
#include <audioapi/encoding/OggStreamWriter.h>
#include <audioapi/external/include/opus/opus.h>
#include <audioapi/external/include/opus/opus_multistream.h>
#include <audioapi/utils/AudioBuffer.hpp>
#include <audioapi/utils/AudioFileProperties.h>
#include <audioapi/utils/FileSystem.hpp>
#include <audioapi/utils/Macros.h>
#include <audioapi/utils/UnitConversion.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace audioapi::ogg_opus {

namespace {

constexpr int OPUS_SAMPLE_RATE = 48000;
/// 20 ms, the Opus frame size with the best quality/overhead balance (RFC 6716 §2.1.4).
constexpr int FRAMES_PER_PACKET = 960;
/// Per channel pair, so mono and stereo get 96 kb/s and 5.1 gets 288 kb/s.
constexpr opus_int32 DEFAULT_BIT_RATE_PER_PAIR = 96000;
/// The range OPUS_SET_BITRATE accepts; anything outside it is rejected, not clamped, by libopus.
constexpr opus_int32 MIN_BIT_RATE = 500;
constexpr opus_int32 MAX_BIT_RATE = 512000;
/// libopus never needs more than 1275 bytes per stream for a 20 ms frame; its docs recommend
/// 4000. A multistream packet holds at most one stream per channel.
constexpr size_t MAX_PACKET_BYTES_PER_CHANNEL = 4000;
/// Pages are forced out once a second, so a recording cut short stays playable up to the last
/// completed second (RFC 7845 §4 recommends at most one second of audio per page).
constexpr int PACKETS_PER_FORCED_PAGE = 50;
constexpr int RESAMPLE_MAX_IN_FRAMES = 4096;

constexpr size_t OPUS_HEAD_BYTES = 19;
constexpr unsigned char OPUS_HEAD_VERSION = 1;
/// RFC 7845 §5.1.1: family 0 is mono or stereo with no explicit channel mapping table; family 1
/// covers 1 to 8 channels in Vorbis order and carries the table.
constexpr int CHANNEL_MAPPING_FAMILY_RTP = 0;
constexpr int CHANNEL_MAPPING_FAMILY_VORBIS = 1;
constexpr int MAX_VORBIS_CHANNELS = 8;

/// For each channel in Vorbis order (RFC 7845 §5.1.1.2), the input channel that feeds it. Input
/// above 2 channels is in WAVE order, the one the iOS and Android writers use: L R C LFE, then
/// the surrounds, which for 4 and 6 channels is the Web Audio quad and 5.1 order.
constexpr std::array<std::array<int, MAX_VORBIS_CHANNELS>, MAX_VORBIS_CHANNELS> kVorbisOrderSource =
    {{
        {0},                      // mono
        {0, 1},                   // L R
        {0, 2, 1},                // L C R            <- L R C
        {0, 1, 2, 3},             // L R Ls Rs
        {0, 2, 1, 3, 4},          // L C R Ls Rs      <- L R C Ls Rs
        {0, 2, 1, 4, 5, 3},       // L C R Ls Rs LFE  <- L R C LFE Ls Rs
        {0, 2, 1, 5, 6, 4, 3},    // L C R Ls Rs Cs LFE <- L R C LFE Cs Ls Rs
        {0, 2, 1, 6, 7, 4, 5, 3}, // L C R Ls Rs Rls Rrs LFE <- L R C LFE Rls Rrs Ls Rs
    }};

constexpr unsigned int BITS_PER_BYTE = 8;
constexpr unsigned int BYTE_MASK = 0xFFU;

} // namespace

struct EncoderState {
  EncoderState() = default;
  DELETE_COPY_AND_MOVE(EncoderState);

  ::OpusMSEncoder *opus = nullptr;
  OggStreamWriter ogg;

  int channelCount = 0;
  int mappingFamily = CHANNEL_MAPPING_FAMILY_RTP;
  int streamCount = 0;
  int coupledStreamCount = 0;
  /// Stream channel of each Vorbis-order channel, written to OpusHead for family 1.
  std::array<unsigned char, MAX_VORBIS_CHANNELS> mapping{};
  /// Encoder lookahead in 48 kHz frames; a decoder discards this many frames at the start.
  int preSkip = 0;
  /// 48 kHz frames the Opus encoder has coded, padding included.
  int64_t encodedFrames = 0;
  /// 48 kHz frames of converted input, which is what a decoder must give back.
  int64_t inputFramesAt48k = 0;
  int packetsSinceForcedPage = 0;

  /// One packet of interleaved frames; the unused tail is silence.
  std::vector<float> pendingInterleaved;
  int pendingFrames = 0;
  std::vector<unsigned char> packet;
  /// Input-rate zeros pushed through the resampler to flush its tail.
  std::unique_ptr<AudioBuffer> silence;

  // Conversion to the file layout, rebuilt per input format.
  size_t maxInputFrames = 0;
  float inputSampleRate = 0.0F;
  ChannelRemixer remixer;
  /// Rate conversion only.
  std::unique_ptr<r8b::MultiChannelResampler> resampler;
  std::unique_ptr<AudioBuffer> resampled;
  int64_t resamplerInputFrames = 0;
  int64_t resamplerOutputFrames = 0;

  ~EncoderState() {
    release();
  }

  void release() {
    if (opus != nullptr) {
      opus_multistream_encoder_destroy(opus);
      opus = nullptr;
    }
    ogg.close();
    remixer = ChannelRemixer();
    inputSampleRate = 0.0F;
    resampler.reset();
    resampled.reset();
    silence.reset();
  }
};

namespace {

/// Little-endian, as every multi-byte field of the Opus headers is.
void appendLittleEndian(std::vector<unsigned char> &out, uint32_t value, unsigned int byteCount) {
  for (unsigned int byte = 0; byte < byteCount; ++byte) {
    out.push_back(static_cast<unsigned char>((value >> (byte * BITS_PER_BYTE)) & BYTE_MASK));
  }
}

void appendLe16(std::vector<unsigned char> &out, uint16_t value) {
  appendLittleEndian(out, value, sizeof(uint16_t));
}

void appendLe32(std::vector<unsigned char> &out, uint32_t value) {
  appendLittleEndian(out, value, sizeof(uint32_t));
}

/// RFC 7845 §5.1. The input sample rate field only records the rate before encoding; players
/// decode at 48 kHz regardless, and the file is written at that rate.
std::vector<unsigned char> opusHead(const EncoderState &state) {
  std::vector<unsigned char> head;
  head.reserve(OPUS_HEAD_BYTES + 2 + MAX_VORBIS_CHANNELS);
  head.insert(head.end(), {'O', 'p', 'u', 's', 'H', 'e', 'a', 'd'});
  head.push_back(OPUS_HEAD_VERSION);
  head.push_back(static_cast<unsigned char>(state.channelCount));
  appendLe16(head, static_cast<uint16_t>(state.preSkip));
  appendLe32(head, static_cast<uint32_t>(OPUS_SAMPLE_RATE));
  appendLe16(head, 0); // output gain, Q7.8 dB
  head.push_back(static_cast<unsigned char>(state.mappingFamily));
  if (state.mappingFamily != CHANNEL_MAPPING_FAMILY_RTP) {
    head.push_back(static_cast<unsigned char>(state.streamCount));
    head.push_back(static_cast<unsigned char>(state.coupledStreamCount));
    head.insert(head.end(), state.mapping.begin(), state.mapping.begin() + state.channelCount);
  }
  return head;
}

/// RFC 7845 §5.2, with the libopus version as the vendor string and no user comments.
std::vector<unsigned char> opusTags() {
  const std::string vendor = opus_get_version_string();
  std::vector<unsigned char> tags;
  tags.insert(tags.end(), {'O', 'p', 'u', 's', 'T', 'a', 'g', 's'});
  appendLe32(tags, static_cast<uint32_t>(vendor.size()));
  tags.insert(tags.end(), vendor.begin(), vendor.end());
  appendLe32(tags, 0);
  return tags;
}

/// Each header packet gets a page of its own (RFC 7845 §3).
Result<NoneType, std::string> writeHeaders(EncoderState &state) {
  const auto head = opusHead(state);
  auto headResult = state.ogg.submit(head.data(), head.size(), 0, true, false);
  if (headResult.is_err()) {
    return headResult;
  }
  auto headPages = state.ogg.writePages(true);
  if (headPages.is_err()) {
    return headPages;
  }

  const auto tags = opusTags();
  auto tagsResult = state.ogg.submit(tags.data(), tags.size(), 0, false, false);
  if (tagsResult.is_err()) {
    return tagsResult;
  }
  return state.ogg.writePages(true);
}

/// Codes the pending packet; its silent tail must already be zeroed when it is partial.
Result<NoneType, std::string>
encodePendingPacket(EncoderState &state, int64_t granulePosition, bool endOfStream) {
  const int bytes = opus_multistream_encode_float(
      state.opus,
      state.pendingInterleaved.data(),
      FRAMES_PER_PACKET,
      state.packet.data(),
      static_cast<opus_int32>(state.packet.size()));
  if (bytes < 0) {
    return Err(std::string("Opus encoding failed: ") + opus_strerror(bytes));
  }
  state.encodedFrames += FRAMES_PER_PACKET;
  state.pendingFrames = 0;

  auto submitResult = state.ogg.submit(
      state.packet.data(), static_cast<size_t>(bytes), granulePosition, false, endOfStream);
  if (submitResult.is_err()) {
    return submitResult;
  }

  ++state.packetsSinceForcedPage;
  const bool forcePage = endOfStream || state.packetsSinceForcedPage >= PACKETS_PER_FORCED_PAGE;
  if (forcePage) {
    state.packetsSinceForcedPage = 0;
  }
  auto pagesResult = state.ogg.writePages(forcePage);
  if (pagesResult.is_err()) {
    return pagesResult;
  }
  return forcePage ? state.ogg.flush() : Ok(None);
}

/// Interleaves 48 kHz frames in the file layout into packets, in Vorbis channel order, coding
/// each one as it fills.
Result<NoneType, std::string>
queueFrames(EncoderState &state, const AudioBuffer &frames, int numFrames) {
  const int channelCount = state.channelCount;
  const auto &sourceChannel = kVorbisOrderSource[channelCount - 1];
  int consumed = 0;
  while (consumed < numFrames) {
    const int take = std::min(FRAMES_PER_PACKET - state.pendingFrames, numFrames - consumed);
    float *destination =
        state.pendingInterleaved.data() + static_cast<size_t>(state.pendingFrames) * channelCount;
    for (int frame = 0; frame < take; ++frame) {
      for (int channel = 0; channel < channelCount; ++channel) {
        destination[frame * channelCount + channel] =
            (*frames.getChannel(sourceChannel[channel]))[consumed + frame];
      }
    }
    state.pendingFrames += take;
    consumed += take;
    state.inputFramesAt48k += take;

    if (state.pendingFrames == FRAMES_PER_PACKET) {
      auto result = encodePendingPacket(state, state.encodedFrames + FRAMES_PER_PACKET, false);
      if (result.is_err()) {
        return result;
      }
    }
  }
  return Ok(None);
}

/// r8brain compensates its latency by holding back a group delay's worth of output, so the
/// last input frames only come out once silence is pushed after them.
Result<NoneType, std::string> drainResampler(EncoderState &state) {
  if (state.resampler == nullptr) {
    return Ok(None);
  }
  const auto expectedOutputFrames = static_cast<int64_t>(std::llround(
      static_cast<double>(state.resamplerInputFrames) * OPUS_SAMPLE_RATE / state.inputSampleRate));

  const int drainSteps = state.resampler->getDrainSteps();
  for (int step = 0; step < drainSteps && state.resamplerOutputFrames < expectedOutputFrames;
       ++step) {
    const int produced =
        state.resampler->process(*state.silence, r8b::DRAIN_STEP_FRAMES, *state.resampled);
    if (produced <= 0) {
      continue;
    }
    const auto take = static_cast<int>(
        std::min<int64_t>(produced, expectedOutputFrames - state.resamplerOutputFrames));
    state.resamplerOutputFrames += produced;
    auto result = queueFrames(state, *state.resampled, take);
    if (result.is_err()) {
      return result;
    }
  }
  return Ok(None);
}

/// Pads the stream with silence until a decoder's output covers every input frame after
/// pre-skip, then trims the surplus through the last granule position (RFC 7845 §4.4).
Result<NoneType, std::string> finishStream(EncoderState &state) {
  auto drainResult = drainResampler(state);
  if (drainResult.is_err()) {
    return drainResult;
  }

  const int64_t endGranulePosition = state.inputFramesAt48k + state.preSkip;
  while (true) {
    std::fill(
        state.pendingInterleaved.begin() +
            static_cast<std::ptrdiff_t>(state.pendingFrames) * state.channelCount,
        state.pendingInterleaved.end(),
        0.0F);
    const bool last = state.encodedFrames + FRAMES_PER_PACKET >= endGranulePosition;
    auto result = encodePendingPacket(
        state, last ? endGranulePosition : state.encodedFrames + FRAMES_PER_PACKET, last);
    if (result.is_err() || last) {
      return result;
    }
  }
}

} // namespace

OggOpusEncoder::OggOpusEncoder(const EncoderSettings &settings)
    : AudioEncoder(settings), state_(std::make_unique<EncoderState>()) {}

OggOpusEncoder::~OggOpusEncoder() {
  if (isOpen()) {
    close();
  }
}

OpenEncoderResult OggOpusEncoder::open(
    const StreamFormat &inputFormat,
    const EncoderOutputSpec &outputSpec,
    const std::string &filePath) {
  if (isOpen()) {
    return Err("Encoder already open");
  }
  if (outputSpec.container != AudioContainer::OGG || outputSpec.codec != AudioCodec::OPUS) {
    return Err(
        std::string("The Ogg/Opus encoder cannot write ") + toString(outputSpec.codec) + " in " +
        toString(outputSpec.container));
  }
  if (inputFormat.layout.sampleRate <= 0 || inputFormat.layout.channelCount <= 0) {
    return Err("Invalid input format: sampleRate and channelCount must be greater than 0");
  }
  if (settings_.fileLayout.channelCount < 1 ||
      settings_.fileLayout.channelCount > MAX_VORBIS_CHANNELS) {
    return Err("Opus files hold 1 to 8 channels");
  }

  outputSpec_ = outputSpec;
  filePath_ = filePath;
  resetEncodedDuration();

  EncoderState &state = *state_;
  state.release();
  state.channelCount = settings_.fileLayout.channelCount;
  state.mappingFamily =
      state.channelCount > 2 ? CHANNEL_MAPPING_FAMILY_VORBIS : CHANNEL_MAPPING_FAMILY_RTP;
  state.encodedFrames = 0;
  state.inputFramesAt48k = 0;
  state.packetsSinceForcedPage = 0;
  state.pendingFrames = 0;
  state.pendingInterleaved.assign(
      static_cast<size_t>(FRAMES_PER_PACKET) * state.channelCount, 0.0F);
  state.packet.assign(MAX_PACKET_BYTES_PER_CHANNEL * state.channelCount, 0);

  int opusError = OPUS_OK;
  state.opus = opus_multistream_surround_encoder_create(
      OPUS_SAMPLE_RATE,
      state.channelCount,
      state.mappingFamily,
      &state.streamCount,
      &state.coupledStreamCount,
      state.mapping.data(),
      OPUS_APPLICATION_AUDIO,
      &opusError);
  if (state.opus == nullptr || opusError != OPUS_OK) {
    state.release();
    return Err(std::string("Failed to create the Opus encoder: ") + opus_strerror(opusError));
  }

  const opus_int32 requestedBitRate = settings_.encoding.bitRate > 0
      ? static_cast<opus_int32>(
            std::min(settings_.encoding.bitRate, static_cast<size_t>(MAX_BIT_RATE)))
      : DEFAULT_BIT_RATE_PER_PAIR * ((state.channelCount + 1) / 2);
  const opus_int32 bitRate = std::clamp(requestedBitRate, MIN_BIT_RATE, MAX_BIT_RATE);
  if (opus_multistream_encoder_ctl(state.opus, OPUS_SET_BITRATE(bitRate)) != OPUS_OK) {
    state.release();
    return Err("Failed to set the Opus bit rate to " + std::to_string(bitRate));
  }
  opus_int32 lookahead = 0;
  if (opus_multistream_encoder_ctl(state.opus, OPUS_GET_LOOKAHEAD(&lookahead)) != OPUS_OK) {
    state.release();
    return Err("Failed to read the Opus encoder lookahead");
  }
  state.preSkip = lookahead;

  auto streamResult = state.ogg.open(filePath);
  if (streamResult.is_err()) {
    // The writer already removed a file it created; one fopen could not open stays as it was.
    state.release();
    return Err(streamResult.unwrap_err());
  }

  auto headersResult = writeHeaders(state);
  if (headersResult.is_err()) {
    discardOutputFile();
    return Err(headersResult.unwrap_err());
  }

  auto conversionResult = prepareConversion(inputFormat);
  if (conversionResult.is_err()) {
    discardOutputFile();
    return Err(conversionResult.unwrap_err());
  }

  markOpen();
  return Ok(filePath_);
}

OpenEncoderResult OggOpusEncoder::reprepareInput(const StreamFormat &inputFormat) {
  if (!isOpen()) {
    return Err("Encoder is not open");
  }
  if (inputFormat.layout.sampleRate <= 0 || inputFormat.layout.channelCount <= 0) {
    return Err("Invalid input format: sampleRate and channelCount must be greater than 0");
  }
  auto conversionResult = prepareConversion(inputFormat);
  if (conversionResult.is_err()) {
    return Err(conversionResult.unwrap_err());
  }
  return Ok(filePath_);
}

Result<NoneType, std::string> OggOpusEncoder::prepareConversion(const StreamFormat &inputFormat) {
  const AudioLayout &inputLayout = inputFormat.layout;
  if (inputLayout.channelCount > MAX_CHANNEL_COUNT) {
    return Err("Channel count exceeds MAX_CHANNEL_COUNT");
  }

  EncoderState &state = *state_;
  // The resampler runs after the remix, on file channels, so a channel-only change keeps it.
  if (inputLayout.sampleRate != state.inputSampleRate) {
    // Replacing the resampler would drop the group delay it still holds back. Drained first, so
    // a failure leaves the encoder on its previous input format.
    auto drainResult = drainResampler(state);
    if (drainResult.is_err()) {
      noteFormatChangeLoss(drainResult.unwrap_err());
      return drainResult;
    }
    state.resampler.reset();
    state.resampled.reset();
    state.inputSampleRate = inputLayout.sampleRate;
    state.resamplerInputFrames = 0;
    state.resamplerOutputFrames = 0;

    if (inputLayout.sampleRate != static_cast<float>(OPUS_SAMPLE_RATE)) {
      state.resampler = std::make_unique<r8b::MultiChannelResampler>(
          inputLayout.sampleRate, OPUS_SAMPLE_RATE, state.channelCount, RESAMPLE_MAX_IN_FRAMES);
      state.resampled = std::make_unique<AudioBuffer>(
          static_cast<size_t>(std::max(1, state.resampler->getMaxOutLen())),
          state.channelCount,
          static_cast<float>(OPUS_SAMPLE_RATE));
      state.silence = std::make_unique<AudioBuffer>(
          r8b::DRAIN_STEP_FRAMES, state.channelCount, inputLayout.sampleRate);
    }
  }

  state.maxInputFrames = std::max<size_t>(inputFormat.maxFramesPerBuffer, 1);
  state.remixer = ChannelRemixer(
      inputLayout.channelCount, state.channelCount, state.maxInputFrames, inputLayout.sampleRate);
  inputFormat_ = inputFormat;
  return Ok(None);
}

Result<NoneType, std::string> OggOpusEncoder::convertAndQueue(
    const AudioBuffer &input,
    int numFrames) {
  EncoderState &state = *state_;
  const auto frames = static_cast<size_t>(numFrames);

  const AudioBuffer &remixed = state.remixer.remix(input, frames);

  if (state.resampler == nullptr) {
    return queueFrames(state, remixed, numFrames);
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
    auto result = queueFrames(state, *state.resampled, produced);
    if (result.is_err()) {
      return result;
    }
  }
  return Ok(None);
}

EncodeResult OggOpusEncoder::encode(const AudioBuffer &input, int numFrames) {
  if (!isOpen()) {
    return Err("Encoder is not open");
  }
  if (numFrames <= 0) {
    return Err("Invalid encode input");
  }
  if (static_cast<size_t>(numFrames) > state_->maxInputFrames) {
    return Err("Encode input exceeds the buffer size declared at open()");
  }

  auto result = convertAndQueue(input, numFrames);
  if (result.is_err()) {
    return Err(result.unwrap_err());
  }
  addEncodedFrames(static_cast<size_t>(numFrames));
  return Ok(static_cast<size_t>(numFrames));
}

CloseEncoderResult OggOpusEncoder::close() {
  if (!isOpen()) {
    return Err("Encoder is not open");
  }
  markClosed();

  EncoderState &state = *state_;
  auto finishResult = finishStream(state);
  if (finishResult.is_ok()) {
    finishResult = state.ogg.flush();
  }
  const std::string error = finishResult.is_err() ? finishResult.unwrap_err() : "";

  const size_t sizeBytes = state.ogg.bytesWritten();
  const double durationSeconds = getEncodedDurationSeconds();
  state.release();
  resetEncodedDuration();

  if (!error.empty()) {
    return Err(error);
  }
  return Ok(std::make_tuple(static_cast<double>(sizeBytes) / MB_IN_BYTES, durationSeconds));
}

size_t OggOpusEncoder::getFileSizeBytes() const {
  return state_->ogg.bytesWritten();
}

/// For a failed open(): a header-only file at the requested path would pass for a recording.
void OggOpusEncoder::discardOutputFile() {
  state_->release();
  file_system::removeFile(filePath_);
}

} // namespace audioapi::ogg_opus

#endif // !RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED
