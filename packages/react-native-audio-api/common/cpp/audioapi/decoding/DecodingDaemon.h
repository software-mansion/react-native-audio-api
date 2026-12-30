#pragma once

#include <audioapi/audiodata/AudioBufferPool.hpp>
#include <audioapi/decoding/DecodedFrameChannel.h>
#include <audioapi/decoding/DecodedFrameReader.h>
#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/decoding/backends/AudioDecoderBackend.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace audioapi {
class StreamSourceNodeTest;
} // namespace audioapi

namespace audioapi::decoding {

struct DecodingDaemonOptions {
  DecoderSource source;
  float contextSampleRate;
  bool loop;
};

/// @brief Properties of the opened source. Fixed once the decoder is open.
struct DecodedStreamInfo {
  int channelCount = 0;
  float sampleRate = 0.0f;
  double duration = 0.0;
  /// See AudioDecoderBackend::isLive().
  bool isLive = false;
};

/// How long to wait for a live source that has nothing to decode yet.
inline constexpr auto SLEEP_DURATION_ON_EMPTY = std::chrono::milliseconds(10);

/// @brief DecodingDaemon is a dedicated thread worker that manages an incremental
/// audio decoder. It takes seek requests from the audio thread, performs seeks on the
/// decoder and decodes audio frames, which the audio thread reads back through tryGetReader().
class DecodingDaemon final {
  friend class audioapi::StreamSourceNodeTest;

 public:
  /// @brief Opens the source at the context's sample rate and starts the decoding thread.
  explicit DecodingDaemon(DecodingDaemonOptions options);
  ~DecodingDaemon();
  DELETE_COPY_AND_MOVE(DecodingDaemon);

  /// @brief Whether the source was opened successfully and has a supported channel count. When
  /// false the daemon thread was never started and no frames will ever be produced.
  [[nodiscard]] bool isOpen() const;

  /// @brief Properties of the opened source; all zero when it failed to open.
  [[nodiscard]] const DecodedStreamInfo &info() const;

  /// @brief Seeks to @p seconds. Requests that pile up before the daemon takes them collapse
  /// into the latest.
  /// @note Audio thread only (the only writer of the seek target).
  void requestSeek(double seconds);

  /// @brief Hands out the reader of the decoded frames for this quantum. After a seek that
  /// succeeded it first drops the frames left from before it; after a rejected one they are still
  /// the ones to play.
  /// @return @c nullptr while a seek is pending: the daemon thread then drains the frame channel,
  /// so nothing else may touch the reader.
  /// @note Audio thread only. Valid until the next requestSeek(), so get it anew in every quantum
  /// and never store it.
  [[nodiscard]] DecodedFrameReader *tryGetReader();

  /// @brief Whether to loop back to the start at end of file.
  void setLoop(bool loop);

  /// @brief Asks the decoding loop to finish its current iteration and exit.
  /// Returns immediately without joining, so it is safe on the audio thread.
  /// Idempotent; the destructor repeats it before joining.
  void requestStop();

 private:
  DecodingDaemon(DecodingDaemonOptions options, std::pair<FrameSender, FrameReceiver> frameChannel);

  /// @brief True from requestSeek until the daemon has performed the latest request.
  [[nodiscard]] bool isSeekPending() const;

  /// @brief Main loop of the daemon thread. Takes seek requests, decodes audio frames,
  /// and sends them to the audio thread.
  void threadFunction();

  /// @brief Ends a wait in threadFunction (seek, stop, or room in the channel).
  void wake();

  std::unique_ptr<AudioDecoderBackend> decoder_;
  DecodedStreamInfo info_;

  /// @brief Decoders write interleaved audio. Split into channels here, not on the audio thread.
  /// Daemon thread only.
  std::vector<float> interleaved_;
  /// @brief For the chunks in the channel, the one the audio thread is reading and the next one to
  /// decode, so the daemon always finds a free buffer. Declared before what holds its leases.
  AudioBufferPool<FRAME_CHANNEL_CAPACITY + 1> pool_;

  FrameSender frameSender_;
  /// @brief The audio thread's, except while a seek is pending: the daemon thread then drains it.
  DecodedFrameReader frameReader_;

  /// @brief Target of the latest seek; written before @ref requestedSeekSeq_ is bumped.
  std::atomic<double> seekTarget_{0.0};
  /// @brief Bumped by every requestSeek. The gate is set while it differs from
  /// @ref resolvedSeekSeq_, so a request superseded before the daemon saw it needs no release.
  std::atomic<uint64_t> requestedSeekSeq_{0};
  /// @brief The request the daemon last performed, published after its stale frames are drained.
  std::atomic<uint64_t> resolvedSeekSeq_{0};
  /// @brief Set by the daemon when a seek succeeds, taken by tryGetReader().
  std::atomic<bool> seekSucceeded_{false};

  /// @brief How the next decoded chunk follows the one before it. Kept until a chunk carries it:
  /// the first read after a seek or a loop restart can come back empty. Daemon thread only.
  ChunkType nextChunkType_{ChunkType::CONTINUOUS};
  /// @brief Where that chunk starts, in seconds, when it is a @c ChunkType::SEEK_START.
  double nextSeekPosition_{0.0};

  std::atomic<bool> loop_;
  /// @brief Bumped by wake(); the daemon waits for it to change while the channel is full.
  std::atomic<uint32_t> wakeSequence_{0};

  /// @brief Cleared by requestStop to end the decoding loop.
  std::atomic<bool> daemonRunning_{true};

  /// @brief The daemon thread that runs the decoding loop. Declared last so it starts after,
  /// and is joined before, everything it uses.
  std::thread daemonThread_;

  /// @brief Performs the latest seek request, if one arrived since the last call.
  /// @return Whether the decoder moved; false if none was pending or it failed.
  bool processPendingSeek();

  /// @brief Reads one quantum of frames from the decoder into @p data, handling EOF and loop-back.
  /// @return true if @p data is filled and ready to send; false if there is nothing to send yet or
  /// the decoder is not open.
  bool decodeNextChunk(DecodedChunk &data);
};

} // namespace audioapi::decoding
