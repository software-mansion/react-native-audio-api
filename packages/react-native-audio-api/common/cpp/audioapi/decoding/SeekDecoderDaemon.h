#pragma once

#include <audioapi/core/utils/Constants.h>
#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/decoding/backends/AudioDecoderBackend.h>
#include <audioapi/utils/SpscChannel.hpp>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <thread>

using namespace audioapi::channels::spsc;

struct SeekDecoderDaemonOptions {
  audioapi::decoding::DecoderSource source;
  float contextSampleRate;
  bool loop;
};

/// @brief Properties of the opened source. Fixed once the decoder is open.
struct DecodedStreamInfo {
  int channelCount = 0;
  float sampleRate = 0.0f;
  double duration = 0.0;
  /// True when the opened source is an FFmpeg HLS live/indefinite stream.
  bool isHlsStreaming = false;
};

/// @brief Target position of a seek, in seconds.
using SeekRequest = double;

enum class StreamState : std::uint8_t { PLAYING, DISCONTINUOUS, END_OF_STREAM };

struct DecoderData {
  /// Fixed inline storage — no heap alloc/free when chunks cross the SPSC channel to the audio
  /// thread. Sized for one decode pull (independent of playback rate; WSOLA consumes at rate).
  static constexpr size_t MAX_FRAMES = audioapi::RENDER_QUANTUM_SIZE;
  static constexpr size_t INTERLEAVED_BUFFER_CAPACITY =
      MAX_FRAMES * static_cast<size_t>(audioapi::MAX_CHANNEL_COUNT);

  std::array<float, INTERLEAVED_BUFFER_CAPACITY> interleavedBuffer{};
  size_t size{};
  double timestamp{0.0};
  StreamState state{StreamState::PLAYING};
};

inline constexpr auto FRAME_OVERFLOW_STRATEGY = OverflowStrategy::WAIT_ON_FULL;
inline constexpr auto FRAME_WAIT_STRATEGY = WaitStrategy::ATOMIC_WAIT;
inline constexpr auto FRAME_CHANNEL_CAPACITY = 64;

using FrameSender = Sender<DecoderData, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>;
using FrameReceiver = Receiver<DecoderData, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>;

inline constexpr auto SLEEP_DURATION_ON_FULL = std::chrono::milliseconds(10);

namespace audioapi {

/// @brief SeekDecoderDaemon is a dedicated thread worker that manages an incremental
/// audio decoder. It takes seek requests from the audio thread, performs seeks on the
/// decoder, decodes audio frames, and sends them to the audio thread through @p frameSender.
class SeekDecoderDaemon final {
 public:
  SeekDecoderDaemon(
      const SeekDecoderDaemonOptions &options,
      FrameSender frameSender,
      std::shared_ptr<FrameReceiver> frameReceiver);

  ~SeekDecoderDaemon();
  DELETE_COPY_AND_MOVE(SeekDecoderDaemon);

  /// @brief Whether the source was opened successfully. When false the daemon
  /// thread was never started and no frames will ever be produced.
  [[nodiscard]] bool isOpen() const;

  /// @brief Properties of the opened source; all zero when it failed to open.
  [[nodiscard]] const DecodedStreamInfo &info() const;

  /// @brief Seeks to @p seconds. Requests that pile up before the daemon takes them collapse
  /// into the latest.
  /// @note Audio thread only (the only writer of the seek target).
  void requestSeek(double seconds);

  /// @brief True from requestSeek until the daemon has performed the latest request.
  [[nodiscard]] bool isSeekPending() const;

  /// @brief Whether a seek landed since the last call. The frames read before it are stale
  /// then; after a rejected seek they are still the ones to play.
  /// @note Audio thread only, and only once isSeekPending() is false.
  [[nodiscard]] bool takeLandedSeek();

  /// @brief Whether to loop back to the start at end of file.
  void setLoop(bool loop);

  /// @brief While idle (paused, or at playback rate 0) nothing consumes frames, so once the
  /// frame channel is full the daemon waits for a wake instead of polling.
  void setIdle(bool idle);

  /// @brief Asks the decoding loop to finish its current iteration and exit.
  /// Returns immediately without joining, so it is safe on the audio thread.
  /// Idempotent; the destructor repeats it before joining.
  void requestStop();

 private:
  /// @brief Main loop of the daemon thread. Takes seek requests, decodes audio frames,
  /// and sends them to the audio thread.
  void threadFunction();

  /// @brief Ends a wait in threadFunction (seek, start or stop).
  void wake();

  std::unique_ptr<decoding::AudioDecoderBackend> decoder_;
  DecodedStreamInfo info_;

  FrameSender frameSender_;
  /// @brief The audio thread's receiver — used only during seek to drain stale frames.
  std::shared_ptr<FrameReceiver> frameReceiverForDrain_;

  /// @brief Target of the latest seek; written before @ref requestedSeekSeq_ is bumped.
  std::atomic<double> seekTarget_{0.0};
  /// @brief Bumped by every requestSeek. The gate is set while it differs from
  /// @ref resolvedSeekSeq_, so a request superseded before the daemon saw it needs no release.
  std::atomic<uint64_t> requestedSeekSeq_{0};
  /// @brief The request the daemon last performed, published after its stale frames are drained.
  std::atomic<uint64_t> resolvedSeekSeq_{0};
  /// @brief Set by the daemon when a seek succeeds, taken by takeLandedSeek().
  std::atomic<bool> seekLanded_{false};

  std::atomic<bool> loop_;
  std::atomic<bool> idle_{true};
  /// @brief Bumped by wake(); an idle daemon waits for it to change.
  std::atomic<uint32_t> wakeSequence_{0};

  /// @brief Cleared by requestStop to end the decoding loop.
  std::atomic<bool> daemonRunning_{true};

  /// @brief The daemon thread that runs the decoding loop. Declared last so it starts after,
  /// and is joined before, everything it uses.
  std::thread daemonThread_;

  /// @brief Performs the latest seek request, if one arrived since the last call.
  /// @return The seek if it succeeded; @c std::nullopt if none was pending or it failed.
  std::optional<SeekRequest> processPendingSeek();

  /// @brief Reads one quantum of frames from the decoder into @p data, handling EOF and loop-back.
  /// @param seekRequest if present, marks the chunk as @c StreamState::DISCONTINUOUS with that target.
  /// @return true if @p data is filled and ready to send; false if the decoder is not open or not initialized.
  bool decodeNextChunk(DecoderData &data, const std::optional<SeekRequest> &seekRequest);
};

} // namespace audioapi
