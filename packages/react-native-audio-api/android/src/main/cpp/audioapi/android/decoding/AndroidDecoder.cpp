#include <audioapi/android/decoding/AndroidDecoder.h>
#include <audioapi/android/decoding/AndroidMemoryDataSource.h>
#include <audioapi/android/system/NativeFileInfo.hpp>
#include <audioapi/android/utils/AndroidMediaFormat.h>
#include <audioapi/android/utils/ThroughputHintSession.h>

#include <audioapi/audiodata/AudioBuffer.hpp>
#include <audioapi/dsp/r8brain/Resampler.hpp>
#include <audioapi/encoding/utils/VorbisChannelOrder.h>

#include <android/api-level.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>
#include <chrono>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace audioapi::android::decoding {
namespace {

// Codec output PCM encodings (android.media.AudioFormat constants).
constexpr int ENCODING_PCM_16 = 2;
constexpr int ENCODING_PCM_8 = 3;
constexpr int ENCODING_PCM_FLOAT = 4;
constexpr int RESAMPLE_MAX_IN_FRAMES = 4096;
constexpr int64_t CODEC_TIMEOUT_US = 5000;
constexpr auto CODEC_TIMEOUT = std::chrono::microseconds(CODEC_TIMEOUT_US);
// Track mime the extractor uses for already-decoded PCM (e.g. WAV).
constexpr const char *MIME_AUDIO_RAW = "audio/raw";
constexpr const char *MIME_AUDIO_VORBIS = "audio/vorbis";
constexpr size_t RAW_PACKET_INITIAL_BYTES = size_t{64} * 1024;
constexpr size_t RAW_PACKET_MAX_BYTES = size_t{16} * 1024 * 1024;
// Bail out of the drain loop if MediaCodec keeps saying "try again" after EOS
// input without ever flagging EOS output (defensive against a stuck codec).
constexpr int MAX_TRY_AGAIN_AFTER_EOS = 200;

template <auto DeleteFn>
struct FnDeleter {
  void operator()(auto *ptr) const {
    if (ptr != nullptr) {
      DeleteFn(ptr);
    }
  }
};

struct MediaCodecDeleter {
  void operator()(AMediaCodec *codec) const {
    if (codec != nullptr) {
      AMediaCodec_stop(codec);
      AMediaCodec_delete(codec);
    }
  }
};

using MediaExtractorPtr = std::unique_ptr<AMediaExtractor, FnDeleter<AMediaExtractor_delete>>;
using MediaCodecPtr = std::unique_ptr<AMediaCodec, MediaCodecDeleter>;

// Fields of a codec output format; 0 marks a key the format did not carry.
struct CodecOutputFormat {
  int sampleRate = 0;
  int channels = 0;
  int pcmEncoding = ENCODING_PCM_16;
};

CodecOutputFormat readCodecOutputFormat(AMediaFormat *format) {
  CodecOutputFormat fields;
  AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_SAMPLE_RATE, &fields.sampleRate);
  AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &fields.channels);
  if (!AMediaFormat_getInt32(format, "pcm-encoding", &fields.pcmEncoding)) {
    fields.pcmEncoding = ENCODING_PCM_16;
  }
  return fields;
}

// A filled output buffer, or (when outputFormat is set) a format change that
// must apply before the buffers queued after it.
struct AsyncOutputEvent {
  int32_t index = -1;
  AMediaCodecBufferInfo info{};
  std::optional<CodecOutputFormat> outputFormat;
};

// Buffer indices handed over by the codec's callback thread in async mode.
// After a flush, callbacks already in flight may still deliver indices from
// before it; those buffers are no longer owned by the client, so their
// getInputBuffer / getOutputBuffer lookup fails and the event is dropped.
struct AsyncCodecEvents {
  std::mutex mutex;
  std::condition_variable ready;
  std::deque<int32_t> inputs;
  std::deque<AsyncOutputEvent> outputs;
  bool failed = false;
  // The NDK delivers every callback on one thread of its own.
  std::atomic<pid_t> callbackThreadId{0};

  void clear() {
    std::scoped_lock lock(mutex);
    inputs.clear();
    outputs.clear();
    failed = false;
  }
};

void onAsyncInputAvailable(AMediaCodec * /*codec*/, void *userdata, int32_t index) {
  auto &events = *static_cast<AsyncCodecEvents *>(userdata);
  events.callbackThreadId.store(gettid(), std::memory_order_relaxed);
  {
    std::scoped_lock lock(events.mutex);
    // A stale pre-flush callback and a fresh one can name the same buffer.
    if (std::find(events.inputs.begin(), events.inputs.end(), index) == events.inputs.end()) {
      events.inputs.push_back(index);
    }
  }
  events.ready.notify_one();
}

void onAsyncOutputAvailable(
    AMediaCodec * /*codec*/,
    void *userdata,
    int32_t index,
    AMediaCodecBufferInfo *info) {
  auto &events = *static_cast<AsyncCodecEvents *>(userdata);
  {
    std::scoped_lock lock(events.mutex);
    events.outputs.push_back(AsyncOutputEvent{.index = index, .info = *info});
  }
  events.ready.notify_one();
}

void onAsyncFormatChanged(AMediaCodec * /*codec*/, void *userdata, AMediaFormat *format) {
  auto &events = *static_cast<AsyncCodecEvents *>(userdata);
  const CodecOutputFormat fields = readCodecOutputFormat(format);
  // The NDK hands the callback a copy it never frees.
  AMediaFormat_delete(format);
  {
    std::scoped_lock lock(events.mutex);
    events.outputs.push_back(AsyncOutputEvent{.outputFormat = fields});
  }
  events.ready.notify_one();
}

void onAsyncError(
    AMediaCodec * /*codec*/,
    void *userdata,
    media_status_t /*error*/,
    int32_t /*actionCode*/,
    const char * /*detail*/) {
  auto &events = *static_cast<AsyncCodecEvents *>(userdata);
  {
    std::scoped_lock lock(events.mutex);
    events.failed = true;
  }
  events.ready.notify_one();
}

bool writeAll(int fd, const audioapi::decoding::EncodedBytes &data) {
  size_t written = 0;
  while (written < data.size()) {
    const ssize_t chunk = ::write(fd, data.data() + written, data.size() - written);
    if (chunk < 0 && errno == EINTR) {
      continue;
    }
    if (chunk <= 0) {
      return false;
    }
    written += static_cast<size_t>(chunk);
  }
  return true;
}

// tmpfile() tries /data/local/tmp and /tmp, which app processes cannot write to,
// so the file goes to the app's cache directory instead.
audioapi::decoding::DecoderResult attachMemoryExtractorViaTempFile(
    AMediaExtractor *extractor,
    const audioapi::decoding::EncodedBytes &data) {
  std::string path = NativeFileInfo::getCacheDir() + "/audioapi-decode-XXXXXX";
  const int fd = ::mkostemp(path.data(), O_CLOEXEC);
  if (fd < 0) {
    return Err(
        "AndroidDecoder::open: failed to create temp file '" + path + "': " + std::strerror(errno));
  }
  // Unlinked at once: the file lives only while an fd is open on it, so it is
  // never left behind in the cache directory.
  ::unlink(path.c_str());

  if (!writeAll(fd, data)) {
    const std::string reason = std::strerror(errno);
    ::close(fd);
    return Err("AndroidDecoder::open: temp file write failed: " + reason);
  }

  const media_status_t status =
      AMediaExtractor_setDataSourceFd(extractor, fd, 0, static_cast<off64_t>(data.size()));
  // The extractor duplicates the fd; ours can be closed immediately.
  ::close(fd);
  if (status != AMEDIA_OK) {
    return Err("AndroidDecoder::open setDataSourceFd failed");
  }
  return Ok(None);
}

} // namespace

// Native reader state, reached through AndroidDecoder::impl_. Kept out of the
// shared header so NDK types never leak into cross-platform code.
struct AndroidDecoderState {
  // Declaration order matters: destroy codec before extractor; keep encoded
  // bytes / data source alive until the extractor is torn down.
  audioapi::decoding::EncodedBytes encodedMemory;
  MemoryDataSourceContext memorySourceContext{};
  AndroidMemoryDataSource dataSource;
  MediaExtractorPtr extractor;
  // Outlives the codec, whose callbacks write into it until AMediaCodec_delete.
  std::unique_ptr<AsyncCodecEvents> asyncEvents;
  MediaCodecPtr codec;
  // The track is already PCM: packets are converted directly and no codec runs.
  bool rawPcmTrack = false;
  std::vector<uint8_t> rawPacket;

  int audioTrackIndex = -1;
  std::string codecMime;
  // Requested client rate from open() (0 = follow codec native rate).
  int requestedOutputSampleRate = 0;
  int nativeSampleRate = 0;
  int outputRate = 0;
  int channels = 0;
  int pcmEncoding = ENCODING_PCM_16;
  double durationSeconds = 0.0;

  // Decoded PCM at the codec's native rate, interleaved float, waiting to be
  // served (no resampling) or fed into the resampler.
  std::vector<float> nativeLeftover;
  size_t nativeCursor = 0;
  // Resampled PCM at the requested output rate, interleaved float.
  std::vector<float> outLeftover;
  size_t outCursor = 0;

  bool inputEnded = false;
  bool outputEnded = false;
  int tryAgainAfterEos = 0;

  // Present only when native rate differs from the requested output rate.
  std::unique_ptr<r8b::MultiChannelResampler> resampler;
  std::unique_ptr<AudioBuffer> resampleIn;
  std::unique_ptr<AudioBuffer> resampleOut;
  // Frames into and out of the current resampler, so the drain at end of
  // stream knows how much output is still held back.
  int64_t resamplerInputFrames = 0;
  int64_t resamplerOutputFrames = 0;
  bool resamplerDrained = false;

  // Decoding is a chain of short bursts on threads in two processes; none of
  // them stays busy long enough for the CPU governor to raise clocks, which
  // roughly halves decoding speed. The session asks for those clocks on our
  // side of the chain: the decoding thread and the codec callback thread.
  std::unique_ptr<ThroughputHintSession> throughputHint;
  bool throughputHintRequested = false;
};

namespace {

void compactConsumed(std::vector<float> &buffer, size_t &cursor) {
  if (cursor == 0) {
    return;
  }
  if (cursor >= buffer.size()) {
    buffer.clear();
  } else {
    buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(cursor));
  }
  cursor = 0;
}

/// Returns the samples it appended.
std::span<float>
appendNativePcm(AndroidDecoderState &state, const uint8_t *bytes, size_t byteCount) {
  compactConsumed(state.nativeLeftover, state.nativeCursor);
  auto &pcm = state.nativeLeftover;
  const size_t base = pcm.size();
  if (state.pcmEncoding == ENCODING_PCM_FLOAT) {
    const size_t sampleCount = byteCount / sizeof(float);
    pcm.resize(base + sampleCount);
    std::memcpy(pcm.data() + base, bytes, sampleCount * sizeof(float));
    return std::span(pcm).subspan(base);
  }
  if (state.pcmEncoding == ENCODING_PCM_8) {
    pcm.resize(base + byteCount);
    float *out = pcm.data() + base;
    for (size_t i = 0; i < byteCount; ++i) {
      out[i] = (static_cast<float>(bytes[i]) - 128.0f) / 128.0f;
    }
    return std::span(pcm).subspan(base);
  }
  const size_t sampleCount = byteCount / sizeof(int16_t);
  pcm.resize(base + sampleCount);
  float *out = pcm.data() + base;
  // memcpy per sample: codec output buffers carry no int16 alignment guarantee.
  for (size_t i = 0; i < sampleCount; ++i) {
    int16_t sample = 0;
    std::memcpy(&sample, bytes + i * sizeof(int16_t), sizeof(sample));
    out[i] = static_cast<float>(sample) / 32768.0f;
  }
  return std::span(pcm).subspan(base);
}

void setupResamplerIfNeeded(AndroidDecoderState &state) {
  if (state.channels <= 0) {
    state.channels = 1;
  }
  if (state.nativeSampleRate <= 0) {
    state.nativeSampleRate = 44100;
  }

  state.outputRate = state.requestedOutputSampleRate > 0 ? state.requestedOutputSampleRate
                                                         : state.nativeSampleRate;
  state.resamplerInputFrames = 0;
  state.resamplerOutputFrames = 0;
  state.resamplerDrained = false;

  if (state.outputRate == state.nativeSampleRate) {
    state.resampler.reset();
    state.resampleIn.reset();
    state.resampleOut.reset();
    return;
  }

  state.resampler = std::make_unique<r8b::MultiChannelResampler>(
      state.nativeSampleRate, state.outputRate, state.channels, RESAMPLE_MAX_IN_FRAMES);
  state.resampleIn = std::make_unique<AudioBuffer>(
      static_cast<size_t>(RESAMPLE_MAX_IN_FRAMES),
      state.channels,
      static_cast<float>(state.nativeSampleRate));
  state.resampleOut = std::make_unique<AudioBuffer>(
      static_cast<size_t>(std::max(1, state.resampler->getMaxOutLen())),
      state.channels,
      static_cast<float>(state.outputRate));
}

// Applies MediaCodec output format. When rate/channels change vs track metadata
// (common with AAC), rebuilds the resampler and drops PCM produced under the
// previous layout so leftover samples are not misinterpreted.
void applyCodecOutputFormat(AndroidDecoderState &state, const CodecOutputFormat &format) {
  const int previousChannels = state.channels;
  const int previousNativeRate = state.nativeSampleRate;

  state.pcmEncoding = format.pcmEncoding;
  if (format.channels > 0) {
    state.channels = format.channels;
  } else if (state.channels <= 0) {
    state.channels = 1;
  }
  if (format.sampleRate > 0) {
    state.nativeSampleRate = format.sampleRate;
  } else if (state.nativeSampleRate <= 0) {
    state.nativeSampleRate = 44100;
  }

  if (state.channels == previousChannels && state.nativeSampleRate == previousNativeRate) {
    return;
  }

  state.nativeLeftover.clear();
  state.nativeCursor = 0;
  state.outLeftover.clear();
  state.outCursor = 0;
  setupResamplerIfNeeded(state);
}

// Fills the codec input buffer at `index` with the next extractor packet, or
// with end-of-stream once the extractor runs dry. Returns false when the
// buffer is not ours (a stale async index) and nothing was queued.
bool queueNextPacket(AndroidDecoderState &state, size_t index) {
  auto *codec = state.codec.get();
  auto *extractor = state.extractor.get();

  size_t bufSize = 0;
  uint8_t *buf = AMediaCodec_getInputBuffer(codec, index, &bufSize);
  if (buf == nullptr) {
    return false;
  }

  const ssize_t sampleSize = AMediaExtractor_readSampleData(extractor, buf, bufSize);
  if (sampleSize < 0) {
    AMediaCodec_queueInputBuffer(codec, index, 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
    state.inputEnded = true;
  } else {
    const int64_t pts = AMediaExtractor_getSampleTime(extractor);
    AMediaCodec_queueInputBuffer(codec, index, 0, static_cast<size_t>(sampleSize), pts, 0);
    AMediaExtractor_advance(extractor);
  }
  return true;
}

/// Android's Vorbis decoder hands channels out in the order the file stores them, Vorbis order,
/// where every other decoder gives WAVE order.
void reorderVorbisToWave(std::span<float> interleaved, int channels) {
  if (channels < 3 || channels > audioapi::encoding::vorbis_order::MAX_CHANNELS) {
    return;
  }
  const auto &sourceChannel = audioapi::encoding::vorbis_order::kSourceChannel[channels - 1];
  std::array<float, audioapi::encoding::vorbis_order::MAX_CHANNELS> frame{};
  for (size_t start = 0; start + channels <= interleaved.size(); start += channels) {
    for (int channel = 0; channel < channels; ++channel) {
      frame[sourceChannel[channel]] = interleaved[start + channel];
    }
    std::copy_n(frame.begin(), channels, interleaved.begin() + static_cast<std::ptrdiff_t>(start));
  }
}

// Appends the PCM of the codec output buffer at `index` to nativeLeftover and
// hands the buffer back. Sets outputEnded at EOS. A buffer that is not ours
// (a stale async index) is ignored, EOS flag included.
void drainOutputBuffer(
    AndroidDecoderState &state,
    size_t index,
    const AMediaCodecBufferInfo &info) {
  auto *codec = state.codec.get();

  size_t outBufSize = 0;
  uint8_t *outBuf = AMediaCodec_getOutputBuffer(codec, index, &outBufSize);
  if (outBuf == nullptr) {
    return;
  }

  state.tryAgainAfterEos = 0;
  const auto offset = std::min(static_cast<size_t>(std::max(info.offset, 0)), outBufSize);
  const auto size = std::min(static_cast<size_t>(std::max(info.size, 0)), outBufSize - offset);
  if (size > 0) {
    const auto pcm = appendNativePcm(state, outBuf + offset, size);
    if (state.codecMime == MIME_AUDIO_VORBIS) {
      reorderVorbisToWave(pcm, state.channels);
    }
  }
  AMediaCodec_releaseOutputBuffer(codec, index, false);
  if ((info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0) {
    state.outputEnded = true;
  }
}

void countTryAgainAfterEos(AndroidDecoderState &state) {
  if (state.inputEnded && ++state.tryAgainAfterEos > MAX_TRY_AGAIN_AFTER_EOS) {
    state.outputEnded = true;
  }
}

// Sync mode: feeds at most one input packet and drains at most one output
// buffer, each behind a blocking dequeue call.
void pumpCodecSync(AndroidDecoderState &state) {
  auto *codec = state.codec.get();

  if (!state.inputEnded) {
    const ssize_t inIndex = AMediaCodec_dequeueInputBuffer(codec, CODEC_TIMEOUT_US);
    if (inIndex >= 0 && !queueNextPacket(state, static_cast<size_t>(inIndex))) {
      state.inputEnded = true;
    }
  }

  AMediaCodecBufferInfo info{};
  const ssize_t outIndex = AMediaCodec_dequeueOutputBuffer(codec, &info, CODEC_TIMEOUT_US);
  if (outIndex >= 0) {
    drainOutputBuffer(state, static_cast<size_t>(outIndex), info);
  } else if (outIndex == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
    AMediaFormat *outFormat = AMediaCodec_getOutputFormat(codec);
    if (outFormat != nullptr) {
      applyCodecOutputFormat(state, readCodecOutputFormat(outFormat));
      AMediaFormat_delete(outFormat);
    }
  } else if (outIndex == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
    countTryAgainAfterEos(state);
  }
}

// Async mode: waits for the codec callbacks, then feeds every input buffer and
// drains every output buffer they announced. Skipping the dequeue calls saves
// two of the six blocking codec round trips each packet costs in sync mode.
void pumpCodecAsync(AndroidDecoderState &state) {
  auto &events = *state.asyncEvents;
  std::deque<int32_t> inputs;
  std::deque<AsyncOutputEvent> outputs;
  bool failed = false;
  {
    std::unique_lock lock(events.mutex);
    events.ready.wait_for(lock, CODEC_TIMEOUT, [&] {
      return events.failed || !events.outputs.empty() ||
          (!state.inputEnded && !events.inputs.empty());
    });
    failed = events.failed;
    if (!state.inputEnded) {
      inputs.swap(events.inputs);
    }
    outputs.swap(events.outputs);
  }

  if (failed) {
    state.outputEnded = true;
    return;
  }
  if (inputs.empty() && outputs.empty()) {
    countTryAgainAfterEos(state);
    return;
  }

  for (const int32_t index : inputs) {
    if (state.inputEnded) {
      break;
    }
    queueNextPacket(state, static_cast<size_t>(index));
  }
  for (const auto &event : outputs) {
    if (state.outputEnded) {
      break;
    }
    if (event.outputFormat.has_value()) {
      applyCodecOutputFormat(state, *event.outputFormat);
    } else {
      drainOutputBuffer(state, static_cast<size_t>(event.index), event.info);
    }
  }
}

// Raw PCM track: converts the next extractor packet without a codec round trip.
void pumpRawPcm(AndroidDecoderState &state) {
  auto *extractor = state.extractor.get();
  ssize_t packetBytes =
      AMediaExtractor_readSampleData(extractor, state.rawPacket.data(), state.rawPacket.size());
  // readSampleData also fails when the packet outgrows the buffer; a packet
  // still has a timestamp then, while the end of the track has none.
  while (packetBytes < 0 && AMediaExtractor_getSampleTime(extractor) >= 0 &&
         state.rawPacket.size() < RAW_PACKET_MAX_BYTES) {
    state.rawPacket.resize(state.rawPacket.size() * 2);
    packetBytes =
        AMediaExtractor_readSampleData(extractor, state.rawPacket.data(), state.rawPacket.size());
  }
  if (packetBytes < 0) {
    state.inputEnded = true;
    state.outputEnded = true;
    return;
  }
  appendNativePcm(state, state.rawPacket.data(), static_cast<size_t>(packetBytes));
  AMediaExtractor_advance(extractor);
}

// Advances the codec, appending whatever PCM it produced to nativeLeftover.
// Sets outputEnded at EOS.
void pumpCodec(AndroidDecoderState &state) {
  if (state.outputEnded) {
    return;
  }
  if (state.rawPcmTrack) {
    pumpRawPcm(state);
  } else if (state.asyncEvents != nullptr) {
    pumpCodecAsync(state);
  } else {
    pumpCodecSync(state);
  }
}

size_t availableFrames(const std::vector<float> &buffer, size_t cursor, int channels) {
  if (channels <= 0 || cursor >= buffer.size()) {
    return 0;
  }
  return (buffer.size() - cursor) / static_cast<size_t>(channels);
}

void appendResampled(AndroidDecoderState &state, int frames) {
  const auto channels = static_cast<size_t>(state.channels);
  compactConsumed(state.outLeftover, state.outCursor);
  const size_t base = state.outLeftover.size();
  state.outLeftover.resize(base + static_cast<size_t>(frames) * channels);
  state.resampleOut->interleaveTo(state.outLeftover.data() + base, static_cast<size_t>(frames));
}

// r8brain holds back a group delay's worth of output, so the last input frames
// only come out once silence is pushed after them. Returns the output frames
// that brought; 0 once nothing more is held back (true end of stream).
size_t drainResampler(AndroidDecoderState &state) {
  if (state.resamplerDrained) {
    return 0;
  }
  state.resamplerDrained = true;
  state.resampleIn->zero();
  size_t drained = 0;
  state.resampler->drain(
      *state.resampleIn,
      *state.resampleOut,
      state.resamplerInputFrames,
      state.resamplerOutputFrames,
      [&](const AudioBuffer &, int count) {
        appendResampled(state, count);
        drained += static_cast<size_t>(count);
        return true;
      });
  return drained;
}

// Pulls native PCM through the resampler, appending output-rate PCM to
// outLeftover. Returns the number of output frames produced; 0 means true EOF
// (native stream exhausted). The resampler has warm-up latency and may emit 0
// frames for a small input block, so we keep feeding until it produces output
// or the codec is drained — returning 0 early would be misread as end-of-stream
// by callers (and could trigger a loop-to-start seek).
size_t produceResampled(AndroidDecoderState &state) {
  while (true) {
    const int ch = state.channels;

    while (availableFrames(state.nativeLeftover, state.nativeCursor, ch) == 0 &&
           !state.outputEnded) {
      pumpCodec(state);
    }

    // Format change during pump may drop the resampler when native rate now
    // matches the requested output rate — hand control back to the native path.
    if (state.resampler == nullptr) {
      if (availableFrames(state.nativeLeftover, state.nativeCursor, state.channels) > 0 ||
          !state.outputEnded) {
        return 1;
      }
      return 0;
    }

    // Format may have changed during pumpCodec; re-read channel count.
    const int channels = state.channels;
    const size_t availIn = availableFrames(state.nativeLeftover, state.nativeCursor, channels);
    if (availIn == 0) {
      // Codec fully drained and no leftover: flush what the resampler holds,
      // then report the genuine EOF.
      return drainResampler(state);
    }

    const auto inFrames = static_cast<int>(std::min<size_t>(availIn, RESAMPLE_MAX_IN_FRAMES));
    state.resampleIn->deinterleaveFrom(
        state.nativeLeftover.data() + state.nativeCursor, static_cast<size_t>(inFrames));
    state.nativeCursor += static_cast<size_t>(inFrames) * static_cast<size_t>(channels);

    const int outFrames = state.resampler->process(*state.resampleIn, inFrames, *state.resampleOut);
    state.resamplerInputFrames += inFrames;
    if (outFrames <= 0) {
      // Resampler still warming up: feed more input rather than signalling EOF.
      continue;
    }

    state.resamplerOutputFrames += outFrames;
    appendResampled(state, outFrames);
    return static_cast<size_t>(outFrames);
  }
}

// Selects the audio track and reads container metadata. Metadata channels/rate
// are provisional — settleCodecOutputFormat() replaces them with what MediaCodec
// actually produces before open() publishes them.
audioapi::decoding::DecoderResult configureExtractorMetadata(
    AndroidDecoderState &state,
    int outputSampleRate) {
  auto *extractor = state.extractor.get();
  const auto trackCount = static_cast<int>(AMediaExtractor_getTrackCount(extractor));
  AMediaFormat *format = nullptr;

  for (int i = 0; i < trackCount; ++i) {
    AMediaFormat *candidate = AMediaExtractor_getTrackFormat(extractor, i);
    const char *mime = nullptr;
    if (AMediaFormat_getString(candidate, AMEDIAFORMAT_KEY_MIME, &mime) && mime != nullptr &&
        isAudioMime(mime)) {
      state.audioTrackIndex = i;
      format = candidate;
      break;
    }
    AMediaFormat_delete(candidate);
  }

  if (state.audioTrackIndex < 0 || format == nullptr) {
    return Err("AndroidDecoder: no audio track found");
  }

  if (AMediaExtractor_selectTrack(extractor, state.audioTrackIndex) != AMEDIA_OK) {
    AMediaFormat_delete(format);
    return Err("AndroidDecoder: selectTrack failed");
  }

  const char *mime = nullptr;
  AMediaFormat_getString(format, AMEDIAFORMAT_KEY_MIME, &mime);
  state.codecMime = mime != nullptr ? mime : "audio/mp4a-latm";
  AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_SAMPLE_RATE, &state.nativeSampleRate);
  AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &state.channels);
  state.rawPcmTrack = state.codecMime == MIME_AUDIO_RAW;
  if (state.rawPcmTrack) {
    state.pcmEncoding = readCodecOutputFormat(format).pcmEncoding;
    int32_t maxPacketBytes = 0;
    AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_MAX_INPUT_SIZE, &maxPacketBytes);
    state.rawPacket.resize(
        std::max(RAW_PACKET_INITIAL_BYTES, static_cast<size_t>(std::max(maxPacketBytes, 0))));
  }
  int64_t durationUs = 0;
  AMediaFormat_getInt64(format, AMEDIAFORMAT_KEY_DURATION, &durationUs);
  AMediaFormat_delete(format);

  state.durationSeconds = durationUs > 0 ? static_cast<double>(durationUs) / 1e6 : 0.0;
  state.requestedOutputSampleRate = outputSampleRate;
  setupResamplerIfNeeded(state);
  return Ok(None);
}

// Routes codec buffer notifications into state.asyncEvents. Must run before
// configure; returns false, leaving the codec in sync mode, below API 28.
bool enableAsyncCallbacks(AndroidDecoderState &state, AMediaCodec *codec) {
  if (__builtin_available(android 28, *)) {
    auto events = std::make_unique<AsyncCodecEvents>();
    const AMediaCodecOnAsyncNotifyCallback callbacks{
        .onAsyncInputAvailable = onAsyncInputAvailable,
        .onAsyncOutputAvailable = onAsyncOutputAvailable,
        .onAsyncFormatChanged = onAsyncFormatChanged,
        .onAsyncError = onAsyncError,
    };
    if (AMediaCodec_setAsyncNotifyCallback(codec, callbacks, events.get()) != AMEDIA_OK) {
      return false;
    }
    state.asyncEvents = std::move(events);
    return true;
  }
  return false;
}

// Joins the calling (decoding) thread and the codec callback thread into one
// performance hint session. Tried once per decoder; without support it is a no-op.
void startThroughputHint(AndroidDecoderState &state) {
  state.throughputHintRequested = true;
  std::vector<int32_t> threadIds{gettid()};
  if (state.asyncEvents != nullptr) {
    const pid_t callbackThreadId =
        state.asyncEvents->callbackThreadId.load(std::memory_order_relaxed);
    if (callbackThreadId != 0 && callbackThreadId != threadIds.front()) {
      threadIds.push_back(callbackThreadId);
    }
  }
  state.throughputHint = ThroughputHintSession::create(threadIds);
}

audioapi::decoding::DecoderResult ensureCodecStarted(AndroidDecoderState &state) {
  if (state.codec != nullptr || state.rawPcmTrack) {
    return Ok(None);
  }
  if (state.extractor == nullptr || state.audioTrackIndex < 0) {
    return Err("AndroidDecoder: extractor is not configured");
  }

  AMediaFormat *format =
      AMediaExtractor_getTrackFormat(state.extractor.get(), state.audioTrackIndex);
  if (format == nullptr) {
    return Err("AndroidDecoder: getTrackFormat failed");
  }

  AMediaCodec *codec = AMediaCodec_createDecoderByType(state.codecMime.c_str());
  if (codec == nullptr) {
    AMediaFormat_delete(format);
    return Err("AndroidDecoder: createDecoderByType failed");
  }
  state.asyncEvents.reset();
  enableAsyncCallbacks(state, codec);
  if (AMediaCodec_configure(codec, format, nullptr, nullptr, 0) != AMEDIA_OK) {
    AMediaCodec_delete(codec);
    state.asyncEvents.reset();
    AMediaFormat_delete(format);
    return Err("AndroidDecoder: configure failed");
  }
  AMediaFormat_delete(format);

  if (AMediaCodec_start(codec) != AMEDIA_OK) {
    AMediaCodec_delete(codec);
    state.asyncEvents.reset();
    return Err("AndroidDecoder: start failed");
  }

  state.codec.reset(codec);
  state.inputEnded = false;
  state.outputEnded = false;
  state.tryAgainAfterEos = 0;
  return Ok(None);
}

// Starts the codec and pumps it until it commits to an output format, so
// channels/rate are final before callers size buffers against outputChannels().
// Track metadata can disagree with what the codec produces — HE-AAC v2 declares
// one channel in the container and decodes to two — and learning that only
// during the first read would overflow buffers already sized from the metadata.
// Frames decoded here stay in nativeLeftover and are served by the first read.
audioapi::decoding::DecoderResult settleCodecOutputFormat(AndroidDecoderState &state) {
  if (auto started = ensureCodecStarted(state); started.is_err()) {
    return started;
  }

  while (availableFrames(state.nativeLeftover, state.nativeCursor, state.channels) == 0 &&
         !state.outputEnded) {
    pumpCodec(state);
  }
  return Ok(None);
}

audioapi::decoding::DecoderResult attachMemoryExtractor(
    AndroidDecoderState &state,
    audioapi::decoding::EncodedBytes data) {
  state.extractor.reset(AMediaExtractor_new());
  if (state.extractor == nullptr) {
    return Err("AndroidDecoder::open: AMediaExtractor_new failed");
  }

  AMediaExtractor *extractor = state.extractor.get();
  if (android_get_device_api_level() >= kMediaDataSourceMinApiLevel) {
    return attachMemoryExtractorViaDataSource(
        extractor,
        state.dataSource,
        state.encodedMemory,
        state.memorySourceContext,
        std::move(data));
  }

  return attachMemoryExtractorViaTempFile(extractor, data);
}

} // namespace

AndroidDecoder::AndroidDecoder() = default;

AndroidDecoder::~AndroidDecoder() {
  close();
}

audioapi::decoding::DecoderResult AndroidDecoder::open(
    const audioapi::decoding::LocalFileSource &source) {
  close();
  if (source.path.empty()) {
    return Err("AndroidDecoder::open failed: path is empty");
  }

  auto state = std::make_unique<AndroidDecoderState>();
  state->extractor.reset(AMediaExtractor_new());
  if (state->extractor == nullptr) {
    return Err("AndroidDecoder::open: AMediaExtractor_new failed");
  }

  // AMediaExtractor_setDataSource treats a plain path as a URI and routes it
  // through the media HTTP service, which is unavailable to app processes on
  // some devices ("NdkMediaExtractor: can't create http service", status
  // -10002). Local files must use the fd overload.
  // source.path is already a decoded filesystem path; decoding it again would
  // turn a literal "%20" in a file name into a space.
  const int fd = ::open(source.path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return Err(
        "AndroidDecoder::open: failed to open '" + source.path + "': " + std::strerror(errno));
  }

  struct stat fileInfo{};
  if (::fstat(fd, &fileInfo) != 0) {
    ::close(fd);
    return Err(
        "AndroidDecoder::open: failed to stat '" + source.path + "': " + std::strerror(errno));
  }

  const media_status_t status = AMediaExtractor_setDataSourceFd(
      state->extractor.get(), fd, 0, static_cast<off64_t>(fileInfo.st_size));
  // The extractor duplicates the fd; ours can be closed immediately.
  ::close(fd);
  if (status != AMEDIA_OK) {
    return Err("AndroidDecoder::open setDataSourceFd failed");
  }

  return finishOpeningDecoder(std::move(state), source.sampleRate);
}

audioapi::decoding::DecoderResult AndroidDecoder::open(
    const audioapi::decoding::EncodedMemorySource &source) {
  close();
  if (source.data.empty()) {
    return Err("AndroidDecoder::open failed: empty input");
  }

  auto state = std::make_unique<AndroidDecoderState>();

  return attachMemoryExtractor(*state, source.data).and_then([&] {
    return finishOpeningDecoder(std::move(state), source.sampleRate);
  });
}

audioapi::decoding::DecoderResult AndroidDecoder::finishOpeningDecoder(
    std::unique_ptr<AndroidDecoderState> state,
    int sampleRate) {
  if (auto configured = configureExtractorMetadata(*state, sampleRate); configured.is_err()) {
    return configured;
  }

  if (auto settled = settleCodecOutputFormat(*state); settled.is_err()) {
    return settled;
  }

  outputChannels_ = state->channels;
  outputSampleRate_ = state->outputRate;
  framePosition_ = 0;
  setTotalPcmFramesFromDuration(state->durationSeconds);
  impl_ = std::move(state);
  open_ = true;
  return Ok(None);
}

size_t AndroidDecoder::readPcmFrames(float *outInterleaved, size_t frameCount) {
  if (!open_ || impl_ == nullptr || outInterleaved == nullptr || frameCount == 0 ||
      outputChannels_ <= 0) {
    return 0;
  }

  auto &state = *impl_;
  if (ensureCodecStarted(state).is_err()) {
    return 0;
  }
  if (preferThroughput_ && !state.throughputHintRequested) {
    startThroughputHint(state);
  }
  const auto workStart = std::chrono::steady_clock::now();

  size_t filled = 0; // frames
  // The caller sized outInterleaved from outputChannels(), so this call must
  // never write wider frames than that. open() settles the codec format up
  // front, so a change here is anomalous — stop rather than overflow, and keep
  // the published layout stable for the frames already written.
  const int callerChannels = outputChannels_;

  while (filled < frameCount) {
    if (state.channels != callerChannels) {
      break;
    }
    outputSampleRate_ = state.outputRate;

    const bool resample = state.resampler != nullptr;
    std::vector<float> &served = resample ? state.outLeftover : state.nativeLeftover;
    size_t &cursor = resample ? state.outCursor : state.nativeCursor;

    const size_t avail = availableFrames(served, cursor, callerChannels);
    if (avail > 0) {
      const size_t take = std::min(avail, frameCount - filled);
      const size_t samples = take * static_cast<size_t>(callerChannels);
      std::memcpy(
          outInterleaved + filled * static_cast<size_t>(callerChannels),
          served.data() + cursor,
          samples * sizeof(float));
      cursor += samples;
      filled += take;
      continue;
    }

    if (resample) {
      if (produceResampled(state) == 0) {
        break; // EOF: native exhausted and codec ended.
      }
    } else {
      if (state.outputEnded) {
        break;
      }
      pumpCodec(state);
    }
  }

  if (state.throughputHint != nullptr) {
    state.throughputHint->reportWork(std::chrono::steady_clock::now() - workStart);
  }

  framePosition_ += static_cast<int64_t>(filled);
  return filled;
}

audioapi::decoding::DecoderResult AndroidDecoder::seekToTime(double seconds) {
  if (!open_ || impl_ == nullptr || impl_->extractor == nullptr) {
    return Err("AndroidDecoder::seekToTime failed: decoder is not open");
  }
  if (!std::isfinite(seconds) || seconds < 0.0) {
    return Err("AndroidDecoder::seekToTime failed: seconds is not finite");
  }

  auto &state = *impl_;
  if (auto started = ensureCodecStarted(state); started.is_err()) {
    return started;
  }

  const auto seekUs = static_cast<int64_t>(std::llround(seconds * 1e6));
  if (AMediaExtractor_seekTo(state.extractor.get(), seekUs, AMEDIAEXTRACTOR_SEEK_CLOSEST_SYNC) !=
      AMEDIA_OK) {
    return Err("AndroidDecoder::seekToTime: AMediaExtractor_seekTo failed");
  }
  if (state.codec != nullptr) {
    AMediaCodec_flush(state.codec.get());
  }
  if (state.asyncEvents != nullptr) {
    // A flushed async codec stays silent until restarted.
    state.asyncEvents->clear();
    if (AMediaCodec_start(state.codec.get()) != AMEDIA_OK) {
      return Err("AndroidDecoder::seekToTime: restarting the codec after flush failed");
    }
  }

  state.nativeLeftover.clear();
  state.nativeCursor = 0;
  state.outLeftover.clear();
  state.outCursor = 0;
  state.inputEnded = false;
  state.outputEnded = false;
  state.tryAgainAfterEos = 0;

  // Reset resampler state so pre-seek samples don't smear into the new position.
  if (state.resampler != nullptr) {
    setupResamplerIfNeeded(state);
  }

  framePosition_ =
      static_cast<int64_t>(std::llround(seconds * static_cast<double>(outputSampleRate_)));
  return Ok(None);
}

void AndroidDecoder::setPreferThroughput(bool preferThroughput) {
  preferThroughput_ = preferThroughput;
  if (!preferThroughput && impl_ != nullptr) {
    // Closing the session lets the clocks drop; re-enabling starts a new one.
    impl_->throughputHint.reset();
    impl_->throughputHintRequested = false;
  }
}

void AndroidDecoder::releaseImpl() {
  impl_.reset();
}

} // namespace audioapi::android::decoding

namespace audioapi::decoding {

std::unique_ptr<PlatformDecoder> createPlatformDecoder() {
  return std::make_unique<android::decoding::AndroidDecoder>();
}

bool prefersPlatformDecoder() {
  // MediaCodec is very slow compared to miniaudio; it is left with what miniaudio can't decode
  // (AAC/M4A).
  return false;
}

} // namespace audioapi::decoding
