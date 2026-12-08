#pragma once

#include <audioapi/utils/Macros.h>
#include <oboe/Oboe.h>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>

#include <audioapi/core/AudioPlayer.h>
#include <audioapi/core/types/AudioContextOptions.h>

namespace audioapi {

using namespace oboe;

class AndroidAudioPlayer : public AudioPlayer,
                           public AudioStreamErrorCallback,
                           public std::enable_shared_from_this<AndroidAudioPlayer> {
 public:
  AndroidAudioPlayer(
      const std::function<void(DSPAudioBuffer *, int)> &renderAudio,
      float sampleRate,
      std::mutex *driverMutex,
      AudioContextLatencyHint latencyHint,
      AndroidOutputProfile outputProfile);

  ~AndroidAudioPlayer() override {
    cleanup();
  }

  DELETE_COPY_AND_MOVE(AndroidAudioPlayer);

  bool start() override;
  void stop() override;
  bool resume() override;
  void suspend() override;
  void cleanup() override;

  [[nodiscard]] bool isRunning() const override;

  [[nodiscard]] double getBaseLatency() const override;
  [[nodiscard]] double getOutputLatency() const override;

  /// Maps the stream position Oboe reports as presented (`getTimestamp`) onto context frames.
  /// Without a device timestamp (OpenSL ES, or right after start) it assumes the last callback's
  /// first frame plays one output latency after that callback ran.
  [[nodiscard]] std::optional<OutputPresentation> getOutputPresentation() override;

  void onErrorAfterClose(AudioStream *audioStream, Result error) override;

  /// @brief Reopens a media stream that is not on NativeOutputRouting's pinned device, keeping
  /// it running or paused as it was. Blocks while the stream reopens.
  void followPinnedOutputDevice();

  /// @brief Binds the context, then lists this player with NativeOutputRouting.
  void bindContext(const std::weak_ptr<AudioContext> &context) override;

 private:
  /// @brief One stream's data callback, stamped with the generation the stream opened in.
  class StreamDataCallback : public AudioStreamDataCallback {
   public:
    StreamDataCallback(std::shared_ptr<AndroidAudioPlayer> player, uint64_t generation)
        : player_(std::move(player)), generation_(generation) {}

    DataCallbackResult onAudioReady(AudioStream *oboeStream, void *audioData, int32_t numFrames)
        override {
      return player_->renderStream(generation_, oboeStream, audioData, numFrames);
    }

   private:
    const std::shared_ptr<AndroidAudioPlayer> player_;
    const uint64_t generation_;
  };

  std::shared_ptr<AudioStream> mStream_;
  /// Advanced by cleanupLocked before a stream closes. A callback stamped with an older
  /// generation belongs to a closed stream and returns without touching the player.
  std::atomic<uint64_t> streamGeneration_{0};
  /// `Locked` methods require it to be held by the caller and must not call the public locking methods.
  /// When both locks are needed, `driverMutex_` is taken first.
  mutable std::mutex streamMutex_;
  std::atomic<bool> isInitialized_{false};
  /// Updated on the audio thread from each Oboe callback `numFrames`.
  std::atomic<int32_t> lastCallbackFrameCount_{0};
  AndroidOutputProfile outputProfile_;
  /// The pinned device the current stream was opened for, even when the open fell back to the
  /// platform's choice; guarded by `streamMutex_`.
  int32_t streamPinnedDeviceId_ = oboe::kUnspecified;
  /// Audio thread only. Counts down to the next check that the callback thread is still pinned.
  uint32_t callbacksUntilAffinityCheck_{0};
  /// `steady_clock` time of the last `startStreamLocked`; guarded by `streamMutex_`.
  std::int64_t streamStartedAtNs_ = 0;
  /// Stream position of the next frame `onAudioReady` renders. On API 30 and lower Oboe splits
  /// one device write into several fixed-size callbacks, which all see the same
  /// `getFramesWritten()`. Audio Thread only.
  std::int64_t streamFramesDelivered_ = 0;
  /// `getFramesWritten()` seen by the previous callback; a change marks a new device write.
  /// Audio Thread only.
  std::int64_t lastFramesWritten_ = -1;

  bool openAudioStreamLocked();
  bool rebuildStreamLocked();
  bool startStreamLocked();
  /// Closes the stream. Its callbacks can still arrive after close() returns on some Android
  /// versions, so it first retires the stream's generation and waits out the callbacks already
  /// inside the render gate; any later one sees the old generation and returns at once.
  /// Disarms the gate, so a caller that restarts the stream reads the gate's state first.
  void cleanupLocked();
  DataCallbackResult
  renderStream(uint64_t generation, AudioStream *oboeStream, void *audioData, int32_t numFrames);
  /// Rebuilds the stream and restarts it if it was running, else fails it as failStreamLocked.
  /// Requires `driverMutex_` and `streamLock` held; may unlock `streamLock`.
  void reopenStreamOrFailLocked(std::unique_lock<std::mutex> &streamLock, AudioContext &context);
  /// Stops the player after losing its stream: reports the failure to `context` when it was
  /// running (unlocking `streamLock` first, since that stops the player through `stop()`),
  /// else only drops the dead stream so `resume()` opens a new one. Requires `driverMutex_`.
  void failStreamLocked(
      std::unique_lock<std::mutex> &streamLock,
      AudioContext &context,
      bool wasRunning);
  [[nodiscard]] bool isRunningLocked() const;
  [[nodiscard]] double getOutputLatencyLocked() const;

  /// Pins the audio thread to the core it runs on
  void keepAudioThreadOnOneCore();
};

} // namespace audioapi
