#pragma once

#include <audioapi/decoding/DecodedFrameChannel.h>
#include <audioapi/decoding/DecodedFrameReader.h>
#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/decoding/backends/AudioDecoderBackend.h>
#include <audioapi/utils/AudioBuffer.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <thread>
#include <utility>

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

inline constexpr auto SLEEP_DURATION_ON_FULL = std::chrono::milliseconds(10);

namespace audioapi {

/// @brief SeekDecoderDaemon is a dedicated thread worker that manages an incremental
/// audio decoder. It takes seek requests from the audio thread, performs seeks on the
/// decoder and decodes audio frames, which the audio thread reads back through this class.
class SeekDecoderDaemon final {
 public:
  explicit SeekDecoderDaemon(const SeekDecoderDaemonOptions &options);
  ~SeekDecoderDaemon();
  DELETE_COPY_AND_MOVE(SeekDecoderDaemon);

  /// @brief Whether the source was opened successfully and has a supported channel count. When
  /// false the daemon thread was never started and no frames will ever be produced.
  [[nodiscard]] bool isOpen() const;

  /// @brief Properties of the opened source; all zero when it failed to open.
  [[nodiscard]] const DecodedStreamInfo &info() const;

  /// @brief Seeks to @p seconds. Requests that pile up before the daemon takes them collapse
  /// into the latest.
  /// @note Audio thread only (the only writer of the seek target).
  void requestSeek(double seconds);

  /// @brief Call before reading in each quantum. After a seek that succeeded it drops the frames
  /// left from before it; after a rejected one they are still the ones to play.
  /// @return false while a seek is pending: the daemon then drains the frame channel from its own
  /// thread, so peekState(), acknowledgeDiscontinuity() and read() must not be called.
  /// @note Audio thread only.
  [[nodiscard]] bool prepareRead();

  /// @brief See DecodedFrameReader::peekState().
  /// @note Audio thread only, after prepareRead() returned true.
  [[nodiscard]] std::optional<StreamState> peekState();

  /// @brief See DecodedFrameReader::acknowledgeDiscontinuity().
  /// @note Audio thread only, after prepareRead() returned true.
  double acknowledgeDiscontinuity();

  /// @brief See DecodedFrameReader::read().
  /// @note Audio thread only, after prepareRead() returned true.
  size_t read(DSPAudioBuffer &destination, size_t destinationOffset, size_t frameCount);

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
  SeekDecoderDaemon(
      const SeekDecoderDaemonOptions &options,
      std::pair<FrameSender, FrameReceiver> frameChannel);

  /// @brief True from requestSeek until the daemon has performed the latest request.
  [[nodiscard]] bool isSeekPending() const;

  /// @brief Main loop of the daemon thread. Takes seek requests, decodes audio frames,
  /// and sends them to the audio thread.
  void threadFunction();

  /// @brief Ends a wait in threadFunction (seek, start or stop).
  void wake();

  std::unique_ptr<decoding::AudioDecoderBackend> decoder_;
  DecodedStreamInfo info_;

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
  /// @brief Set by the daemon when a seek succeeds, taken by prepareRead().
  std::atomic<bool> seekSucceeded_{false};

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
  /// @return The seek target in seconds if it succeeded; @c std::nullopt if none was pending or it
  /// failed.
  std::optional<double> processPendingSeek();

  /// @brief Reads one quantum of frames from the decoder into @p data, handling EOF and loop-back.
  /// @param seekTarget if present, marks the chunk as @c StreamState::DISCONTINUOUS with that target
  /// (seconds).
  /// @return true if @p data is filled and ready to send; false if the decoder is not open or not initialized.
  bool decodeNextChunk(DecoderData &data, std::optional<double> seekTarget);
};

} // namespace audioapi
