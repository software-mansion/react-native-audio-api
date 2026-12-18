#pragma once

#include <audioapi/core/utils/Constants.h>
#include <audioapi/decoding/DecoderSource.h>
#include <audioapi/decoding/backends/AudioDecoderBackend.h>
#include <audioapi/dsp/WsolaTimeStretcher.h>
#include <audioapi/utils/concurrency/SpscChannel.hpp>
#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <thread>

using namespace audioapi::channels::spsc;

struct SeekDecoderDaemonOptions {
  audioapi::decoding::DecoderSource source;
  float contextSampleRate;
  bool loop;
};

struct AudioFileDecoderState {
  // Lifecycle and Sync
  std::atomic<int> pendingOffloadedSeeks{0};

  // Metadata
  std::atomic<int> channelCount{0};
  std::atomic<float> sampleRate{0.0f};
  std::atomic<double> duration{0.0};

  // Playback state
  std::atomic<double> currentTime{0.0};
  std::atomic<bool> loop{false};
  std::atomic<float> playbackRate{1.0f};
  std::atomic<bool> preservesPitch{true};

  /// True when the opened source is an FFmpeg HLS live/indefinite stream.
  std::atomic<bool> isHlsStreaming{false};

  /// True while the node is not playing (before its first start, and while paused). Nothing
  /// consumes frames then, so once the frame channel is full the daemon waits for a wake instead
  /// of polling.
  std::atomic<bool> isPaused{true};
  /// Bumped by wakeDaemon(); a paused daemon waits for it to change.
  std::atomic<uint32_t> wakeSequence{0};

  /// Wakes a daemon waiting while paused (start, a seek, or stop).
  void wakeDaemon() {
    wakeSequence.fetch_add(1, std::memory_order_release);
    wakeSequence.notify_one();
  }
};

struct SeekRequest {
  double seconds = 0;
  SeekRequest() = default;
  explicit SeekRequest(double t) : seconds(t) {}
};

enum class StreamState : std::uint8_t { PLAYING, DISCONTINUOUS, END_OF_STREAM };

struct DecoderData {
  /// Fixed inline storage — no heap alloc/free when chunks cross the SPSC channel to the audio
  /// thread. Sized for one decode pull (independent of playback rate; WSOLA consumes at rate).
  static constexpr size_t MAX_FRAMES = static_cast<size_t>(audioapi::RENDER_QUANTUM_SIZE) *
      audioapi::WsolaTimeStretcher::MAX_PLAYBACK_RATE;
  static constexpr size_t INTERLEAVED_BUFFER_CAPACITY =
      MAX_FRAMES * static_cast<size_t>(audioapi::MAX_CHANNEL_COUNT);

  std::array<float, INTERLEAVED_BUFFER_CAPACITY> interleavedBuffer{};
  size_t size{};
  double timestamp{0.0};
  StreamState state{StreamState::PLAYING};
};

inline constexpr auto COMMAND_OVERFLOW_STRATEGY = OverflowStrategy::OVERWRITE_ON_FULL;
inline constexpr auto COMMAND_WAIT_STRATEGY = WaitStrategy::ATOMIC_WAIT;
inline constexpr auto COMMAND_CHANNEL_CAPACITY = 16;

using CommandSender = Sender<SeekRequest, COMMAND_OVERFLOW_STRATEGY, COMMAND_WAIT_STRATEGY>;
using CommandReceiver = Receiver<SeekRequest, COMMAND_OVERFLOW_STRATEGY, COMMAND_WAIT_STRATEGY>;

inline constexpr auto FRAME_OVERFLOW_STRATEGY = OverflowStrategy::WAIT_ON_FULL;
inline constexpr auto FRAME_WAIT_STRATEGY = WaitStrategy::ATOMIC_WAIT;
inline constexpr auto FRAME_CHANNEL_CAPACITY = 64;

using FrameSender = Sender<DecoderData, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>;
using FrameReceiver = Receiver<DecoderData, FRAME_OVERFLOW_STRATEGY, FRAME_WAIT_STRATEGY>;

inline constexpr auto SLEEP_DURATION_ON_FULL = std::chrono::milliseconds(10);

namespace audioapi {

/// @brief SeekDecoderDaemon is a dedicated thread worker that manages an incremental
/// audio decoder. It listens for seek commands from the JS thread, performs seeks on the
/// decoder, decodes audio frames, and sends decoded planar audio data back to the audio
/// thread via a lock-free SPSC channel.
class SeekDecoderDaemon final {
 public:
  SeekDecoderDaemon(
      const SeekDecoderDaemonOptions &options,
      std::shared_ptr<AudioFileDecoderState> sharedState,
      CommandReceiver commandReceiver,
      FrameSender frameSender,
      std::shared_ptr<FrameReceiver> frameReceiver);

  ~SeekDecoderDaemon();
  DELETE_COPY_AND_MOVE(SeekDecoderDaemon);

  /// @brief Whether the source was opened successfully. When false the daemon
  /// thread was never started and no frames will ever be produced.
  [[nodiscard]] bool isOpen() const;

  /// @brief Asks the decoding loop to finish its current iteration and exit.
  /// Returns immediately without joining, so it is safe on the audio thread.
  /// Idempotent; the destructor repeats it before joining.
  void requestStop();

 private:
  /// @brief Main loop of the daemon thread. Listens for seek commands,
  /// decodes audio frames, and sends decoded data back to the audio thread
  /// via the frameSender SPSC channel.
  void threadFunction();

  std::unique_ptr<decoding::AudioDecoderBackend> decoder_;

  /// @brief Shared state with the AudioFileSourceNode, used for communicating decoder status, metadata, and playback position.
  std::shared_ptr<AudioFileDecoderState> sharedState_;
  /// @brief Receiving end of seek commands from the JS thread
  CommandReceiver commandReceiver_;
  /// @brief Sending end for decoded audio frames back to the audio thread
  FrameSender frameSender_;
  /// @brief Pointer to the audio thread's receiver — used only during seek to drain stale frames.
  /// Shared ownership mirrors the node, which holds the same receiver for its render path.
  std::shared_ptr<FrameReceiver> frameReceiverForDrain_;

  /// @brief The daemon thread that runs the decoding loop.
  std::thread daemonThread_;

  /// @brief Cleared by the destructor to end the decoding loop before joining.
  std::atomic<bool> daemonRunning_{true};

  /// @brief Drains the command queue and performs all pending seeks.
  /// @return Latest seek request if any were processed; @c std::nullopt if no seek commands were pending.
  std::optional<SeekRequest> processSeekCommands();

  /// @brief Reads one quantum of frames from the decoder into @p data, handling EOF and loop-back.
  /// @param seekRequest if present, marks the chunk as @c StreamState::DISCONTINUOUS with that target.
  /// @return true if @p data is filled and ready to send; false if the decoder is not open or not initialized.
  bool decodeNextChunk(DecoderData &data, const std::optional<SeekRequest> &seekRequest);
};

} // namespace audioapi
